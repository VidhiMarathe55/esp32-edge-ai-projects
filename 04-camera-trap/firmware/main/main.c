/*
 * Night camera trap for the ESP32-P4X-EYE.
 *
 * The OV2710 streams 1280x720 RGB565 through the P4's MIPI-CSI + ISP. Every frame is
 * reduced to a 96x54 luma grid and fed to motion_core. When something big enough moves
 * across the view (K of N frames, with real travel), the trap:
 *   - switches on its light (optional external 850 nm IR, or the white fill light),
 *   - saves a burst of JPEGs to the SD card with the P4's hardware JPEG encoder,
 *   - writes a CSV row (time, box, area, brightness) for later review,
 *   - broadcasts an edge alert to the Tab5 warden console.
 */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "board_pins.h"
#include "camera.h"
#include "driver/gpio.h"
#include "driver/jpeg_encode.h"
#include "edge_alert.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lcd.h"
#include "motion_core.h"
#include "periph.h"
#include "ui.h"

static const char *TAG = "trap";

#define CAM_W        1280
#define CAM_H        720
#define GRID_W       96
#define GRID_H       54
#define PHOTO_DIR    SDCARD_MOUNT_POINT "/trap"
#define CSV_PATH     PHOTO_DIR "/captures.csv"

static mc_detector_t *s_mc;
static jpeg_encoder_handle_t s_jpeg;
static uint8_t *s_jpeg_in, *s_jpeg_out;
static size_t s_jpeg_in_size, s_jpeg_out_size;
static uint32_t s_photo_no, s_seq;

static esp_err_t jpeg_init(void)
{
    const jpeg_encode_engine_cfg_t eng = { .timeout_ms = 200 };
    ESP_RETURN_ON_ERROR(jpeg_new_encoder_engine(&eng, &s_jpeg), TAG, "jpeg engine");
    const jpeg_encode_memory_alloc_cfg_t in_cfg = { .buffer_direction = JPEG_ENC_ALLOC_INPUT_BUFFER };
    const jpeg_encode_memory_alloc_cfg_t out_cfg = { .buffer_direction = JPEG_ENC_ALLOC_OUTPUT_BUFFER };
    s_jpeg_in = jpeg_alloc_encoder_mem(CAM_W * CAM_H * 2, &in_cfg, &s_jpeg_in_size);
    s_jpeg_out = jpeg_alloc_encoder_mem(CAM_W * CAM_H / 2, &out_cfg, &s_jpeg_out_size);
    return (s_jpeg_in && s_jpeg_out) ? ESP_OK : ESP_ERR_NO_MEM;
}

static void lights(bool on, bool night)
{
#if CONFIG_TRAP_IR_GPIO >= 0
    gpio_set_level(CONFIG_TRAP_IR_GPIO, on && night);
#endif
#ifdef CONFIG_TRAP_USE_FILL_LIGHT
    fill_light_set(on && night ? CONFIG_TRAP_FILL_LIGHT_PERCENT : 0);
#endif
    (void)on;
    (void)night;
}

static bool save_photo(const camera_frame_t *f, const mc_result_t *m, int burst_index)
{
    if (!sdcard_is_mounted()) {
        return false;
    }
    size_t bytes = (size_t)f->width * f->height * 2;
    if (bytes > s_jpeg_in_size) {
        return false;
    }
    memcpy(s_jpeg_in, f->rgb565, bytes);
    const jpeg_encode_cfg_t cfg = {
        .width = f->width,
        .height = f->height,
        .src_type = JPEG_ENCODE_IN_FORMAT_RGB565,
        .sub_sample = JPEG_DOWN_SAMPLING_YUV420,
        .image_quality = CONFIG_TRAP_JPEG_QUALITY,
    };
    uint32_t out_size = 0;
    int64_t t0 = esp_timer_get_time();
    if (jpeg_encoder_process(s_jpeg, &cfg, s_jpeg_in, bytes, s_jpeg_out, s_jpeg_out_size, &out_size) != ESP_OK) {
        ESP_LOGW(TAG, "JPEG encode failed");
        return false;
    }
    char path[64];
    snprintf(path, sizeof(path), PHOTO_DIR "/IMG%05" PRIu32 "_%d.jpg", s_photo_no, burst_index);
    FILE *fp = fopen(path, "wb");
    if (!fp) {
        return false;
    }
    fwrite(s_jpeg_out, 1, out_size, fp);
    fclose(fp);
    ESP_LOGI(TAG, "%s: %" PRIu32 " bytes, encoded in %lld ms", path, out_size, (esp_timer_get_time() - t0) / 1000);

    struct stat st;
    bool fresh = stat(CSV_PATH, &st) != 0;
    FILE *csv = fopen(CSV_PATH, "a");
    if (csv) {
        if (fresh) {
            fprintf(csv, "uptime_ms,file,blob_area,bx0,by0,bx1,by1,changed_frac,mean_luma,label\n");
        }
        fprintf(csv, "%lld,%s,%d,%d,%d,%d,%d,%.3f,%.0f,\n", esp_timer_get_time() / 1000, path + strlen(PHOTO_DIR) + 1,
                m->blob_area, m->bx0, m->by0, m->bx1, m->by1, m->changed_frac, m->mean_luma);
        fclose(csv);
    }
    return true;
}

static uint32_t sd_free_mib(void)
{
    uint64_t total = 0, free_b = 0;
    if (sdcard_is_mounted() && esp_vfs_fat_info(SDCARD_MOUNT_POINT, &total, &free_b) == ESP_OK) {
        return (uint32_t)(free_b >> 20);
    }
    return 0;
}

void app_main(void)
{
    ESP_ERROR_CHECK(lcd_init());            /* also powers the camera rail */
    lcd_backlight(60);
    ESP_ERROR_CHECK(fill_light_init());
#if CONFIG_TRAP_IR_GPIO >= 0
    gpio_config_t ir = { .pin_bit_mask = 1ULL << CONFIG_TRAP_IR_GPIO, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&ir);
    gpio_set_level(CONFIG_TRAP_IR_GPIO, 0);
#endif
    bool sd_ok = sdcard_mount() == ESP_OK;
    if (sd_ok) {
        mkdir(PHOTO_DIR, 0775);
    }
    edge_alert_net_start(CONFIG_EDGE_ALERT_WIFI_SSID, CONFIG_EDGE_ALERT_WIFI_PASSWORD);
    ESP_ERROR_CHECK(jpeg_init());

    s_mc = heap_caps_malloc(sizeof(mc_detector_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ESP_ERROR_CHECK(s_mc ? ESP_OK : ESP_ERR_NO_MEM);
    mc_config_t mcfg;
    mc_default_config(&mcfg);
    mcfg.diff_threshold = CONFIG_TRAP_DIFF_THRESHOLD;
    mcfg.confirm_k = CONFIG_TRAP_CONFIRM_K;
    mcfg.confirm_n = CONFIG_TRAP_CONFIRM_N;
    mc_init(s_mc, GRID_W, GRID_H, &mcfg);

    ui_state_t ui = { .grid_w = GRID_W, .grid_h = GRID_H, .sd_ok = sd_ok };
    esp_err_t cam = camera_start(CAM_W, CAM_H);
    if (cam != ESP_OK) {
        ESP_LOGE(TAG, "camera failed: %s", esp_err_to_name(cam));
        ui_draw(lcd_fb(), &ui);
        lcd_flush();
        return;
    }

    static uint8_t grid[GRID_W * GRID_H];
    uint32_t frame_no = 0;
    int burst_left = 0;
    int64_t last_burst = 0, fps_t0 = esp_timer_get_time();
    uint32_t fps_frames = 0;

    while (true) {
        camera_frame_t f;
        if (camera_grab(&f) != ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        mc_rgb565_to_grid(f.rgb565, (int)f.width, (int)f.height, (int)f.width, grid, GRID_W, GRID_H);
        mc_result_t m;
        mc_process(s_mc, grid, &m);
        bool night = m.mean_luma < CONFIG_TRAP_NIGHT_LUMA;

        if (m.state == MC_TRIGGER) {
            ui.events++;
            s_photo_no++;
            burst_left = CONFIG_TRAP_BURST;
            lights(true, night);
            edge_alert_t a = {
                .node = CONFIG_EDGE_ALERT_NODE_NAME, .kind = "motion", .label = "movement", .severity = 1,
                .seq = ++s_seq, .uptime_s = (uint32_t)(esp_timer_get_time() / 1000000),
                .value = 100.0f * (float)m.blob_area / (GRID_W * GRID_H), .unit = "%view",
                .msg = CONFIG_TRAP_LOCATION,
            };
            edge_alert_send(&a);
        }
        int64_t now = esp_timer_get_time();
        if (burst_left > 0 && now - last_burst >= (int64_t)CONFIG_TRAP_BURST_GAP_MS * 1000) {
            if (save_photo(&f, &m, CONFIG_TRAP_BURST - burst_left)) {
                ui.captures++;
            }
            last_burst = now;
            if (--burst_left == 0) {
                lights(false, night);
            }
        }

        /* refresh the screen every 4th frame */
        if (frame_no++ % 4 == 0) {
            ui.frame = f.rgb565;
            ui.frame_w = (int)f.width;
            ui.frame_h = (int)f.height;
            ui.motion = m;
            ui.night = night;
            ui.ir_on = burst_left > 0 && night;
            ui.wifi_ok = edge_alert_net_ready();
            ui_draw(lcd_fb(), &ui);
            lcd_flush();
        }
        camera_release(&f);

        fps_frames++;
        if (now - fps_t0 > 2000000) {
            ui.fps = (float)fps_frames * 1e6f / (float)(now - fps_t0);
            fps_frames = 0;
            fps_t0 = now;
            ui.sd_free_mib = sd_free_mib();
        }
    }
}
