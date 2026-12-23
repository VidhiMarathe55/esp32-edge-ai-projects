#include <string.h>
#include "periph.h"
#include "board_pins.h"
#include "driver/gpio.h"
#include "driver/i2s_pdm.h"
#include "driver/ledc.h"
#include "driver/pulse_cnt.h"
#include "driver/sdmmc_host.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "sdmmc_cmd.h"

static const char *TAG = "board";

/* ================= Fill light ================= */

esp_err_t fill_light_init(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = P4EYE_LEDC_TIMER_FILL,
        .freq_hz = 20000,               /* above hearing range, no visible flicker */
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "fill timer");
    const ledc_channel_config_t chan = {
        .gpio_num = P4EYE_FILL_LIGHT,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = P4EYE_LEDC_CHAN_FILL,
        .timer_sel = P4EYE_LEDC_TIMER_FILL,
        .duty = 0,
    };
    return ledc_channel_config(&chan);
}

esp_err_t fill_light_set(int percent)
{
    percent = percent < 0 ? 0 : (percent > 100 ? 100 : percent);
    ESP_RETURN_ON_ERROR(ledc_set_duty(LEDC_LOW_SPEED_MODE, P4EYE_LEDC_CHAN_FILL, (1023u * (uint32_t)percent) / 100u),
                        TAG, "fill duty");
    return ledc_update_duty(LEDC_LOW_SPEED_MODE, P4EYE_LEDC_CHAN_FILL);
}

/* ================= PDM microphone ================= */

static i2s_chan_handle_t s_mic;

esp_err_t mic_init(uint32_t sample_rate_hz)
{
    if (s_mic) {
        return ESP_OK;
    }
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.auto_clear = true;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&chan_cfg, NULL, &s_mic), TAG, "i2s channel");
    const i2s_pdm_rx_config_t pdm_cfg = {
        .clk_cfg = I2S_PDM_RX_CLK_DEFAULT_CONFIG(sample_rate_hz),
        .slot_cfg = I2S_PDM_RX_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .clk = P4EYE_MIC_PDM_CLK,
            .din = P4EYE_MIC_PDM_DIN,
            .invert_flags = { .clk_inv = false },
        },
    };
    ESP_RETURN_ON_ERROR(i2s_channel_init_pdm_rx_mode(s_mic, &pdm_cfg), TAG, "pdm rx");
    return i2s_channel_enable(s_mic);
}

size_t mic_read(int16_t *samples, size_t n, uint32_t timeout_ms)
{
    size_t got = 0;
    if (!s_mic) {
        return 0;
    }
    if (i2s_channel_read(s_mic, samples, n * sizeof(int16_t), &got, timeout_ms) != ESP_OK) {
        /* a timeout still returns the bytes that arrived */
    }
    return got / sizeof(int16_t);
}

/* ================= microSD ================= */

static sdmmc_card_t *s_card;

esp_err_t sdcard_mount(void)
{
    if (s_card) {
        return ESP_OK;
    }
    /* Card supply switch (active low) */
    const gpio_config_t en = {
        .pin_bit_mask = 1ULL << P4EYE_SD_PWR_EN,
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&en), TAG, "sd en");
    gpio_set_level(P4EYE_SD_PWR_EN, 0);
    vTaskDelay(pdMS_TO_TICKS(20));

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_0;
    host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;

    /* SD I/O pins are powered from an on-chip LDO channel */
    sd_pwr_ctrl_ldo_config_t ldo_cfg = { .ldo_chan_id = P4EYE_SD_IO_LDO_CHAN };
    sd_pwr_ctrl_handle_t pwr = NULL;
    ESP_RETURN_ON_ERROR(sd_pwr_ctrl_new_on_chip_ldo(&ldo_cfg, &pwr), TAG, "sd ldo");
    host.pwr_ctrl_handle = pwr;

    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 4;
    slot.clk = P4EYE_SD_CLK;
    slot.cmd = P4EYE_SD_CMD;
    slot.d0 = P4EYE_SD_D0;
    slot.d1 = P4EYE_SD_D1;
    slot.d2 = P4EYE_SD_D2;
    slot.d3 = P4EYE_SD_D3;
    slot.cd = SDMMC_SLOT_NO_CD;
    slot.wp = SDMMC_SLOT_NO_WP;

    const esp_vfs_fat_sdmmc_mount_config_t mount = {
        .format_if_mount_failed = false,
        .max_files = 6,
        .allocation_unit_size = 16 * 1024,
    };
    esp_err_t err = esp_vfs_fat_sdmmc_mount(SDCARD_MOUNT_POINT, &host, &slot, &mount, &s_card);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SD mount failed: %s", esp_err_to_name(err));
        s_card = NULL;
        sd_pwr_ctrl_del_on_chip_ldo(pwr);
        return err;
    }
    sdmmc_card_print_info(stdout, s_card);
    return ESP_OK;
}

bool sdcard_is_mounted(void)
{
    return s_card != NULL;
}

uint32_t sdcard_capacity_mib(void)
{
    if (!s_card) {
        return 0;
    }
    return (uint32_t)(((uint64_t)s_card->csd.capacity * s_card->csd.sector_size) / (1024 * 1024));
}

/* ================= Encoder and buttons ================= */

static pcnt_unit_handle_t s_pcnt;

esp_err_t encoder_init(void)
{
    if (s_pcnt) {
        return ESP_OK;
    }
    gpio_pullup_en(P4EYE_ENC_A);
    gpio_pullup_en(P4EYE_ENC_B);

    const pcnt_unit_config_t unit_cfg = { .high_limit = 30000, .low_limit = -30000 };
    ESP_RETURN_ON_ERROR(pcnt_new_unit(&unit_cfg, &s_pcnt), TAG, "pcnt unit");
    const pcnt_glitch_filter_config_t filter = { .max_glitch_ns = 1000 };
    ESP_RETURN_ON_ERROR(pcnt_unit_set_glitch_filter(s_pcnt, &filter), TAG, "pcnt filter");

    pcnt_channel_handle_t ch_a = NULL, ch_b = NULL;
    const pcnt_chan_config_t a_cfg = { .edge_gpio_num = P4EYE_ENC_A, .level_gpio_num = P4EYE_ENC_B };
    const pcnt_chan_config_t b_cfg = { .edge_gpio_num = P4EYE_ENC_B, .level_gpio_num = P4EYE_ENC_A };
    ESP_RETURN_ON_ERROR(pcnt_new_channel(s_pcnt, &a_cfg, &ch_a), TAG, "pcnt ch a");
    ESP_RETURN_ON_ERROR(pcnt_new_channel(s_pcnt, &b_cfg, &ch_b), TAG, "pcnt ch b");
    /* Full quadrature decoding: 4 counts per detent on a typical encoder */
    pcnt_channel_set_edge_action(ch_a, PCNT_CHANNEL_EDGE_ACTION_DECREASE, PCNT_CHANNEL_EDGE_ACTION_INCREASE);
    pcnt_channel_set_level_action(ch_a, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE);
    pcnt_channel_set_edge_action(ch_b, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_DECREASE);
    pcnt_channel_set_level_action(ch_b, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE);

    ESP_RETURN_ON_ERROR(pcnt_unit_enable(s_pcnt), TAG, "pcnt enable");
    ESP_RETURN_ON_ERROR(pcnt_unit_clear_count(s_pcnt), TAG, "pcnt clear");
    ESP_RETURN_ON_ERROR(pcnt_unit_start(s_pcnt), TAG, "pcnt start");

    const gpio_config_t press = {
        .pin_bit_mask = 1ULL << P4EYE_ENC_PRESS,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    return gpio_config(&press);
}

int encoder_count(void)
{
    int raw = 0;
    if (s_pcnt) {
        pcnt_unit_get_count(s_pcnt, &raw);
    }
    return raw / 4;
}

bool encoder_pressed(void)
{
    return gpio_get_level(P4EYE_ENC_PRESS) == 0;
}

static const gpio_num_t s_btn_pins[BUTTONS_COUNT] = {
    P4EYE_BTN_1, P4EYE_BTN_PREV, P4EYE_BTN_NEXT, P4EYE_BTN_ENTER
};
static const char *s_btn_names[BUTTONS_COUNT] = { "BTN1", "PREV", "NEXT", "ENTER" };

esp_err_t buttons_init(void)
{
    uint64_t mask = 0;
    for (int i = 0; i < BUTTONS_COUNT; i++) {
        mask |= 1ULL << s_btn_pins[i];
    }
    const gpio_config_t cfg = {
        .pin_bit_mask = mask,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    return gpio_config(&cfg);
}

uint32_t buttons_state(void)
{
    uint32_t s = 0;
    for (int i = 0; i < BUTTONS_COUNT; i++) {
        if (gpio_get_level(s_btn_pins[i]) == 0) {
            s |= 1u << i;
        }
    }
    return s;
}

const char *button_name(int index)
{
    return (index >= 0 && index < BUTTONS_COUNT) ? s_btn_names[index] : "?";
}

/* ================= Battery ================= */

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;

esp_err_t battery_init(void)
{
    if (s_adc) {
        return ESP_OK;
    }
    const adc_oneshot_unit_init_cfg_t unit = { .unit_id = P4EYE_BAT_ADC_UNIT };
    ESP_RETURN_ON_ERROR(adc_oneshot_new_unit(&unit, &s_adc), TAG, "adc unit");
    const adc_oneshot_chan_cfg_t chan = { .bitwidth = ADC_BITWIDTH_DEFAULT, .atten = ADC_ATTEN_DB_12 };
    ESP_RETURN_ON_ERROR(adc_oneshot_config_channel(s_adc, P4EYE_BAT_ADC_CHAN, &chan), TAG, "adc chan");
    const adc_cali_curve_fitting_config_t cali = {
        .unit_id = P4EYE_BAT_ADC_UNIT,
        .chan = P4EYE_BAT_ADC_CHAN,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    return adc_cali_create_scheme_curve_fitting(&cali, &s_cali);
}

int battery_mv(void)
{
    int raw = 0, mv = 0;
    if (!s_adc || !s_cali) {
        return -1;
    }
    if (adc_oneshot_read(s_adc, P4EYE_BAT_ADC_CHAN, &raw) != ESP_OK) {
        return -1;
    }
    if (adc_cali_raw_to_voltage(s_cali, raw, &mv) != ESP_OK) {
        return -1;
    }
    return mv * P4EYE_BAT_DIVIDER;
}
