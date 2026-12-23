/*
 * Study-room noise meter for the ESP32-P4X-EYE.
 *
 * The PDM mic is read at 48 kHz, A-weighted and averaged (noise_core). The LCD
 * shows the 1-second level, a quiet/busy/loud zone and the last minute. When
 * it stays above the limit for a few seconds the screen says so and the fill
 * light pulses softly: a silent "please keep it down" for libraries and study
 * rooms. Every minute LAeq and LAmax are appended to a CSV on the SD card.
 *
 * Knob: turn = change the limit, press = fill-light warning on/off.
 */
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lcd.h"
#include "noise_core.h"
#include "periph.h"
#include "ui.h"

static const char *TAG = "noise";
#define LOG_PATH SDCARD_MOUNT_POINT "/noise_log.csv"

static noise_meter_t s_meter;
static noise_alert_t s_alert;
static SemaphoreHandle_t s_lock;
static volatile float s_level_1s;

static void audio_task(void *arg)
{
    static int16_t buf[NC_BLOCK_SAMPLES];
    while (true) {
        size_t n = mic_read(buf, NC_BLOCK_SAMPLES, 500);
        xSemaphoreTake(s_lock, portMAX_DELAY);
        int blocks = nm_process(&s_meter, buf, n);
        for (int i = 0; i < blocks; i++) {
            float l = nm_level_1s(&s_meter);
            na_update(&s_alert, l, 0.125f);
            s_level_1s = l;
        }
        xSemaphoreGive(s_lock);
    }
}

static void log_interval(float leq, float lmax, float alarm_s, float limit)
{
    if (!sdcard_is_mounted()) {
        return;
    }
    struct stat st;
    bool fresh = stat(LOG_PATH, &st) != 0;
    FILE *f = fopen(LOG_PATH, "a");
    if (!f) {
        ESP_LOGW(TAG, "cannot open %s", LOG_PATH);
        return;
    }
    if (fresh) {
        fprintf(f, "uptime_s,laeq_dba,lamax_dba,alarm_s,limit_dba\n");
    }
    fprintf(f, "%" PRId64 ",%.1f,%.1f,%.1f,%.0f\n", esp_timer_get_time() / 1000000, leq, lmax, alarm_s, limit);
    fclose(f);
}

void app_main(void)
{
    ESP_ERROR_CHECK(lcd_init());
    lcd_backlight(80);
    ESP_ERROR_CHECK(fill_light_init());
    ESP_ERROR_CHECK(encoder_init());
    ESP_ERROR_CHECK(mic_init(NC_SAMPLE_RATE_HZ));
    bool sd_ok = sdcard_mount() == ESP_OK;

    s_lock = xSemaphoreCreateMutex();
    float limit = CONFIG_NOISE_LOUD_DB;
    nm_init(&s_meter, (float)CONFIG_NOISE_CAL_OFFSET_DB);
    na_init(&s_alert, limit - 10.0f, limit, 3.0f, (float)CONFIG_NOISE_HOLD_S, 3.0f);
    xTaskCreate(audio_task, "audio", 4096, NULL, 6, NULL);

    ui_state_t ui = { .light_enabled = true, .sd_ok = sd_ok };
    for (int i = 0; i < UI_HISTORY_LEN; i++) {
        ui.history[i] = 0;
    }
    int enc_base = encoder_count();
    bool was_pressed = false;
    int64_t next_second = esp_timer_get_time() + 1000000;
    int64_t next_log = esp_timer_get_time() + (int64_t)CONFIG_NOISE_LOG_PERIOD_S * 1000000;
    float alarm_at_last_log = 0.0f;
    uint32_t frame = 0;

    while (true) {
        /* Knob: limit and light toggle */
        int enc = encoder_count();
        if (enc != enc_base) {
            limit += (float)(enc - enc_base);
            limit = limit < 35 ? 35 : (limit > 90 ? 90 : limit);
            enc_base = enc;
            xSemaphoreTake(s_lock, portMAX_DELAY);
            s_alert.loud_db = limit;
            s_alert.busy_db = limit - 10.0f;
            xSemaphoreGive(s_lock);
        }
        bool pressed = encoder_pressed();
        if (pressed && !was_pressed) {
            ui.light_enabled = !ui.light_enabled;
        }
        was_pressed = pressed;

        xSemaphoreTake(s_lock, portMAX_DELAY);
        ui.level_db = s_level_1s;
        ui.zone = s_alert.zone;
        ui.alarm = s_alert.alarm;
        ui.limit_db = s_alert.loud_db;
        ui.busy_db = s_alert.busy_db;
        float alarm_total = s_alert.alarm_total_s;
        xSemaphoreGive(s_lock);

        int64_t now = esp_timer_get_time();
        if (now >= next_second) {
            next_second += 1000000;
            memmove(ui.history, ui.history + 1, (UI_HISTORY_LEN - 1) * sizeof(float));
            memmove(ui.history_zone, ui.history_zone + 1, (UI_HISTORY_LEN - 1) * sizeof(na_zone_t));
            ui.history[UI_HISTORY_LEN - 1] = ui.level_db;
            ui.history_zone[UI_HISTORY_LEN - 1] = ui.zone;
        }
        if (now >= next_log) {
            next_log += (int64_t)CONFIG_NOISE_LOG_PERIOD_S * 1000000;
            float leq, lmax;
            xSemaphoreTake(s_lock, portMAX_DELAY);
            nm_interval_take(&s_meter, &leq, &lmax);
            xSemaphoreGive(s_lock);
            ui.leq_interval_db = leq;
            log_interval(leq, lmax, alarm_total - alarm_at_last_log, limit);
            alarm_at_last_log = alarm_total;
            ESP_LOGI(TAG, "LAeq,%ds %.1f dBA  LAmax %.1f dBA", CONFIG_NOISE_LOG_PERIOD_S, leq, lmax);
        }

        /* Soft breathing pulse on the fill light while the warning is active */
        if (ui.alarm && ui.light_enabled) {
            float phase = (float)(frame % 20) / 20.0f;
            fill_light_set((int)(10 + 30 * (0.5f - 0.5f * cosf(2.0f * (float)M_PI * phase))));
        } else {
            fill_light_set(0);
        }

        ui_draw(lcd_fb(), &ui);
        lcd_flush();
        frame++;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
