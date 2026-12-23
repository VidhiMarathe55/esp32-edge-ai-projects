/*
 * Acoustic sentinel for the ESP32-P4X-EYE.
 *
 * Listens with the PDM mic at 16 kHz and runs sentinel_dsp on every 16 ms hop.
 * When it hears a scream, breaking glass or a bang it:
 *   - shows a banner on the LCD and flashes the fill light,
 *   - saves a WAV clip (1 s before to 0.25 s after) and a CSV row of features to SD,
 *     which builds a labelled dataset for a learned model later,
 *   - broadcasts an edge alert over Wi-Fi (through the on-board ESP32-C6)
 *     for the Tab5 warden console.
 */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "edge_alert.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lcd.h"
#include "periph.h"
#include "sentinel_dsp.h"
#include "ui.h"

static const char *TAG = "sentinel";

#define RING_SECONDS   6
#define RING_SAMPLES   (SD_SAMPLE_RATE * RING_SECONDS)
#define PRE_ROLL       (SD_SAMPLE_RATE)          /* 1 s */
#define POST_ROLL      (SD_SAMPLE_RATE / 4)      /* 0.25 s */
#define CLIP_DIR       SDCARD_MOUNT_POINT "/events"
#define CSV_PATH       SDCARD_MOUNT_POINT "/events/events.csv"
#define BANNER_S       20

#ifdef CONFIG_SENTINEL_SAVE_OTHER_CLIPS
#define SAVE_OTHER_CLIPS 1
#else
#define SAVE_OTHER_CLIPS 0
#endif

typedef struct {
    sd_event_t ev;
    uint64_t start_sample;
    uint64_t end_sample;
} queued_event_t;

static sd_detector_t *s_det;
static int16_t *s_ring;
static volatile uint64_t s_total;          /* samples written into the ring so far */
static QueueHandle_t s_events;
static SemaphoreHandle_t s_lock;
static ui_state_t s_ui;
static uint32_t s_seq;

/* ---------------------------------------------------------------- audio */

static void on_frame(const sd_frame_features_t *f, float floor_db, void *ctx)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    memcpy(s_ui.bands_db, f->bands_db, sizeof(s_ui.bands_db));
    s_ui.level_db = f->energy_db;
    s_ui.floor_db = floor_db;
    xSemaphoreGive(s_lock);
}

static void on_event(const sd_event_t *ev, void *ctx)
{
    uint64_t processed = *(const uint64_t *)ctx;
    queued_event_t q = { .ev = *ev };
    q.start_sample = (uint64_t)ev->start_frame * SD_HOP;
    q.end_sample = q.start_sample + (uint64_t)(ev->duration_s * SD_SAMPLE_RATE) + SD_FRAME;
    if (q.end_sample > processed) {
        q.end_sample = processed;
    }
    xQueueSend(s_events, &q, 0);
}

static void audio_task(void *arg)
{
    static int16_t buf[SD_HOP * 4];
    while (true) {
        size_t n = mic_read(buf, sizeof(buf) / sizeof(buf[0]), 200);
        uint64_t total = s_total;
        for (size_t i = 0; i < n; i++) {
            s_ring[(total + i) % RING_SAMPLES] = buf[i];
        }
        uint64_t after = total + n;
        sd_process(s_det, buf, n, on_event, on_frame, &after);
        s_total = after;
    }
}

/* ---------------------------------------------------------------- storage */

static void wav_header(FILE *f, uint32_t samples)
{
    uint32_t data = samples * 2, rate = SD_SAMPLE_RATE, byte_rate = rate * 2, riff = 36 + data, fmt_len = 16;
    uint16_t pcm = 1, ch = 1, align = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmt_len, 4, 1, f); fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f);
    fwrite(&byte_rate, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
}

static bool save_clip(const queued_event_t *q, const char *path)
{
    /* wait until the post-roll has been recorded */
    while (s_total < q->end_sample + POST_ROLL) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    uint64_t now = s_total;
    uint64_t from = q->start_sample > PRE_ROLL ? q->start_sample - PRE_ROLL : 0;
    uint64_t to = q->end_sample + POST_ROLL;
    if (now - from > RING_SAMPLES - SD_SAMPLE_RATE / 2) {
        from = now - (RING_SAMPLES - SD_SAMPLE_RATE / 2);   /* oldest audio still safely in the ring */
    }
    FILE *f = fopen(path, "wb");
    if (!f) {
        return false;
    }
    wav_header(f, (uint32_t)(to - from));
    static int16_t chunk[1024];
    for (uint64_t i = from; i < to;) {
        size_t n = 0;
        for (; n < 1024 && i < to; n++, i++) {
            chunk[n] = s_ring[i % RING_SAMPLES];
        }
        fwrite(chunk, 2, n, f);
    }
    fclose(f);
    return true;
}

static void log_csv(const sd_event_t *e, uint32_t up, const char *clip)
{
    struct stat st;
    bool fresh = stat(CSV_PATH, &st) != 0;
    FILE *f = fopen(CSV_PATH, "a");
    if (!f) {
        return;
    }
    if (fresh) {
        fprintf(f, "uptime_s,label,duration_s,peak_rel_db,peak_dbfs,attack_s,voiced_frac,mean_f0_hz,"
                   "mean_centroid_hz,mean_flatness,hf_ratio,tonality,clip,true_label\n");
    }
    fprintf(f, "%" PRIu32 ",%s,%.3f,%.1f,%.1f,%.3f,%.2f,%.0f,%.0f,%.3f,%.3f,%.3f,%s,\n", up, sd_label_name(e->label),
            e->duration_s, e->peak_rel_db, e->peak_dbfs, e->attack_s, e->voiced_frac, e->mean_f0_hz,
            e->mean_centroid_hz, e->mean_flatness, e->hf_ratio, e->tonality, clip ? clip : "");
    fclose(f);
}

/* ---------------------------------------------------------------- reactions */

static void event_task(void *arg)
{
    queued_event_t q;
    uint32_t clip_no = 0;
    while (xQueueReceive(s_events, &q, portMAX_DELAY)) {
        const sd_event_t *e = &q.ev;
        uint32_t up = (uint32_t)(esp_timer_get_time() / 1000000);
        int sev = sd_label_severity(e->label);
        ESP_LOGI(TAG, "%s: %.2f s, +%.0f dB, attack %.0f ms, voiced %.2f, f0 %.0f Hz, hf %.2f, tonal %.2f",
                 sd_label_name(e->label), e->duration_s, e->peak_rel_db, e->attack_s * 1000, e->voiced_frac,
                 e->mean_f0_hz, e->hf_ratio, e->tonality);

        xSemaphoreTake(s_lock, portMAX_DELAY);
        memmove(&s_ui.events[1], &s_ui.events[0], (UI_MAX_EVENTS - 1) * sizeof(ui_event_t));
        s_ui.events[0] = (ui_event_t){ .label = e->label, .peak_rel_db = e->peak_rel_db, .at_s = up };
        if (s_ui.n_events < UI_MAX_EVENTS) {
            s_ui.n_events++;
        }
        if (sev >= 2) {
            s_ui.banner = true;
        }
        xSemaphoreGive(s_lock);

        if (sev >= 2) {
            edge_alert_t a = {
                .node = CONFIG_EDGE_ALERT_NODE_NAME, .kind = "sound", .label = sd_label_name(e->label),
                .severity = sev, .seq = ++s_seq, .uptime_s = up, .value = e->peak_dbfs, .unit = "dBFS",
                .msg = CONFIG_SENTINEL_LOCATION,
            };
            edge_alert_send(&a);
            for (int i = 0; i < 6; i++) {          /* three quick flashes */
                fill_light_set(i % 2 ? 0 : 100);
                vTaskDelay(pdMS_TO_TICKS(120));
            }
        }

        char clip[64] = "";
        if (sdcard_is_mounted() && (sev >= 2 || SAVE_OTHER_CLIPS)) {
            snprintf(clip, sizeof(clip), CLIP_DIR "/%05" PRIu32 "_%s.wav", ++clip_no, sd_label_name(e->label));
            if (save_clip(&q, clip)) {
                xSemaphoreTake(s_lock, portMAX_DELAY);
                s_ui.clips_saved++;
                xSemaphoreGive(s_lock);
            } else {
                clip[0] = '\0';
            }
        }
        if (sdcard_is_mounted()) {
            log_csv(e, up, clip[0] ? clip + strlen(CLIP_DIR) + 1 : NULL);
        }
    }
}

/* ---------------------------------------------------------------- main */

void app_main(void)
{
    ESP_ERROR_CHECK(lcd_init());
    lcd_backlight(70);
    ESP_ERROR_CHECK(fill_light_init());
    ESP_ERROR_CHECK(buttons_init());
    ESP_ERROR_CHECK(encoder_init());
    ESP_ERROR_CHECK(mic_init(SD_SAMPLE_RATE));
    s_ui.sd_ok = sdcard_mount() == ESP_OK;
    if (s_ui.sd_ok) {
        mkdir(CLIP_DIR, 0775);
    }
    edge_alert_net_start(CONFIG_EDGE_ALERT_WIFI_SSID, CONFIG_EDGE_ALERT_WIFI_PASSWORD);

    s_lock = xSemaphoreCreateMutex();
    s_events = xQueueCreate(8, sizeof(queued_event_t));
    s_det = heap_caps_malloc(sizeof(sd_detector_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_ring = heap_caps_calloc(RING_SAMPLES, sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ESP_ERROR_CHECK(s_det && s_ring ? ESP_OK : ESP_ERR_NO_MEM);

    sd_config_t cfg;
    sd_default_config(&cfg);
    cfg.on_db = (float)CONFIG_SENTINEL_ON_DB;
    sd_init(s_det, &cfg);

    xTaskCreatePinnedToCore(audio_task, "audio", 6144, NULL, 7, NULL, 1);
    xTaskCreate(event_task, "events", 6144, NULL, 5, NULL);

    while (true) {
        uint32_t btn = buttons_state();
        bool ack = (btn & (1u << 3)) || encoder_pressed();   /* ENTER or knob press */
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_ui.now_s = (uint32_t)(esp_timer_get_time() / 1000000);
        s_ui.wifi_ok = edge_alert_net_ready();
        if (ack || (s_ui.n_events && s_ui.now_s - s_ui.events[0].at_s > BANNER_S)) {
            s_ui.banner = false;
        }
        ui_state_t snapshot = s_ui;
        xSemaphoreGive(s_lock);
        ui_draw(lcd_fb(), &snapshot);
        lcd_flush();
        vTaskDelay(pdMS_TO_TICKS(66));
    }
}
