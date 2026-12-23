#include <string.h>
#include "lcd.h"
#include "board_pins.h"
#include "driver/ledc.h"
#include "driver/rtc_io.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "lcd";

#define STRIP_LINES 24

static esp_lcd_panel_handle_t s_panel;
static gfx_fb_t s_fb;
static uint16_t *s_strip;            /* internal, DMA-capable bounce buffer */
static SemaphoreHandle_t s_done;

static bool on_trans_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *edata, void *ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_done, &woken);
    return woken == pdTRUE;
}

static esp_err_t power_on(void)
{
    /* GPIO12 enables the LCD (and camera) supply; the BSP drives it as an RTC GPIO */
    ESP_RETURN_ON_ERROR(rtc_gpio_init(P4EYE_LCD_CAM_PWR_EN), TAG, "rtc gpio");
    rtc_gpio_set_direction(P4EYE_LCD_CAM_PWR_EN, RTC_GPIO_MODE_OUTPUT_ONLY);
    rtc_gpio_pulldown_dis(P4EYE_LCD_CAM_PWR_EN);
    rtc_gpio_pullup_dis(P4EYE_LCD_CAM_PWR_EN);
    rtc_gpio_hold_dis(P4EYE_LCD_CAM_PWR_EN);
    rtc_gpio_set_level(P4EYE_LCD_CAM_PWR_EN, 1);
    rtc_gpio_hold_en(P4EYE_LCD_CAM_PWR_EN);
    return ESP_OK;
}

static esp_err_t backlight_init(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = P4EYE_LEDC_TIMER_BL,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "ledc timer");
    const ledc_channel_config_t chan = {
        .gpio_num = P4EYE_LCD_BACKLIGHT,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = P4EYE_LEDC_CHAN_BL,
        .timer_sel = P4EYE_LEDC_TIMER_BL,
        .duty = 0,
        .hpoint = 0,
    };
    return ledc_channel_config(&chan);
}

esp_err_t lcd_backlight(int percent)
{
    if (percent < 0) {
        percent = 0;
    }
    if (percent > 100) {
        percent = 100;
    }
    uint32_t duty = (1023u * (uint32_t)percent) / 100u;
    ESP_RETURN_ON_ERROR(ledc_set_duty(LEDC_LOW_SPEED_MODE, P4EYE_LEDC_CHAN_BL, duty), TAG, "duty");
    return ledc_update_duty(LEDC_LOW_SPEED_MODE, P4EYE_LEDC_CHAN_BL);
}

esp_err_t lcd_init(void)
{
    ESP_RETURN_ON_ERROR(power_on(), TAG, "power");
    ESP_RETURN_ON_ERROR(backlight_init(), TAG, "backlight");

    s_done = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE(s_done, ESP_ERR_NO_MEM, TAG, "sem");

    const size_t strip_bytes = P4EYE_LCD_H_RES * STRIP_LINES * sizeof(uint16_t);
    const spi_bus_config_t bus = {
        .sclk_io_num = P4EYE_LCD_SCLK,
        .mosi_io_num = P4EYE_LCD_MOSI,
        .miso_io_num = GPIO_NUM_NC,
        .quadwp_io_num = GPIO_NUM_NC,
        .quadhd_io_num = GPIO_NUM_NC,
        .max_transfer_sz = strip_bytes,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(P4EYE_LCD_SPI_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "spi bus");

    esp_lcd_panel_io_handle_t io = NULL;
    const esp_lcd_panel_io_spi_config_t io_cfg = {
        .dc_gpio_num = P4EYE_LCD_DC,
        .cs_gpio_num = P4EYE_LCD_CS,
        .pclk_hz = P4EYE_LCD_PCLK_HZ,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 0,
        .trans_queue_depth = 4,
        .on_color_trans_done = on_trans_done,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)P4EYE_LCD_SPI_HOST, &io_cfg, &io),
                        TAG, "panel io");

    const esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = P4EYE_LCD_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7789(io, &panel_cfg, &s_panel), TAG, "st7789");
    esp_lcd_panel_reset(s_panel);
    esp_lcd_panel_init(s_panel);
    esp_lcd_panel_invert_color(s_panel, true);   /* this panel needs inversion, as in the BSP */
    esp_lcd_panel_disp_on_off(s_panel, true);

    s_strip = heap_caps_malloc(strip_bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    s_fb.width = P4EYE_LCD_H_RES;
    s_fb.height = P4EYE_LCD_V_RES;
    s_fb.px = heap_caps_malloc(P4EYE_LCD_H_RES * P4EYE_LCD_V_RES * sizeof(uint16_t),
                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_fb.px) {
        s_fb.px = heap_caps_malloc(P4EYE_LCD_H_RES * P4EYE_LCD_V_RES * sizeof(uint16_t), MALLOC_CAP_8BIT);
    }
    ESP_RETURN_ON_FALSE(s_strip && s_fb.px, ESP_ERR_NO_MEM, TAG, "buffers");
    gfx_fill(&s_fb, GFX_BLACK);
    ESP_LOGI(TAG, "ST7789 %dx%d ready", P4EYE_LCD_H_RES, P4EYE_LCD_V_RES);
    return ESP_OK;
}

gfx_fb_t *lcd_fb(void)
{
    return &s_fb;
}

esp_err_t lcd_flush(void)
{
    ESP_RETURN_ON_FALSE(s_panel, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    for (int y = 0; y < P4EYE_LCD_V_RES; y += STRIP_LINES) {
        int lines = (y + STRIP_LINES > P4EYE_LCD_V_RES) ? P4EYE_LCD_V_RES - y : STRIP_LINES;
        const uint16_t *src = s_fb.px + (size_t)y * P4EYE_LCD_H_RES;
        size_t n = (size_t)lines * P4EYE_LCD_H_RES;
        for (size_t i = 0; i < n; i++) {
            /* the panel expects big-endian RGB565 over SPI */
            s_strip[i] = (uint16_t)((src[i] >> 8) | (src[i] << 8));
        }
        ESP_RETURN_ON_ERROR(esp_lcd_panel_draw_bitmap(s_panel, 0, y, P4EYE_LCD_H_RES, y + lines, s_strip),
                            TAG, "draw");
        xSemaphoreTake(s_done, pdMS_TO_TICKS(200));
    }
    return ESP_OK;
}
