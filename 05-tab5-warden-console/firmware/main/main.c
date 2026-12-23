/*
 * Warden console for the M5Stack Tab5.
 *
 * Listens on the local Wi-Fi for edge alerts (UDP broadcast, JSON, see common/edge_alert)
 * from the acoustic sentinels and camera traps, and:
 *   - shows them on the 5" touch screen, newest first, coloured by severity,
 *   - sounds a two-tone alarm on the speaker while any critical alert is unacknowledged,
 *   - lets the warden acknowledge one alert or all of them with a tap,
 *   - shows which nodes have been heard recently,
 *   - logs every alert to the SD card.
 */
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "alert_store.h"
#include "bsp/esp-bsp.h"
#include "edge_alert.h"
#include "esp_codec_dev.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "lwip/sockets.h"

static const char *TAG = "console";

#define LOG_PATH         BSP_SD_MOUNT_POINT "/alerts.csv"
#define NODE_ONLINE_S    300
#define MAX_CARDS        10
#define TONE_RATE        16000

static as_store_t s_store;
static SemaphoreHandle_t s_lock;
static volatile bool s_dirty = true;
static volatile bool s_silenced;
static bool s_sd_ok;
static uint32_t s_local_seq;

static uint32_t now_s(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000000);
}

/* ------------------------------------------------------------------ network */

static void log_alert(const as_entry_t *e)
{
    if (!s_sd_ok) {
        return;
    }
    struct stat st;
    bool fresh = stat(LOG_PATH, &st) != 0;
    FILE *f = fopen(LOG_PATH, "a");
    if (!f) {
        return;
    }
    if (fresh) {
        fprintf(f, "console_s,node,kind,label,severity,seq,value,unit,msg\n");
    }
    fprintf(f, "%" PRIu32 ",%s,%s,%s,%d,%" PRIu32 ",%.2f,%s,\"%s\"\n", e->received_s, e->a.node, e->a.kind,
            e->a.label, e->a.severity, e->a.seq, e->a.has_value ? e->a.value : 0.0f, e->a.unit, e->a.msg);
    fclose(f);
}

static void ingest(const char *data, size_t len)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    as_result_t r = as_ingest(&s_store, data, len, now_s());
    if (r == AS_ADDED) {
        as_entry_t *e = as_get(&s_store, 0);
        ESP_LOGW(TAG, "ALERT %s/%s sev %d from %s: %s", e->a.kind, e->a.label, e->a.severity, e->a.node, e->a.msg);
        log_alert(e);
        if (e->a.severity >= 3) {
            s_silenced = false;     /* a new critical alert always sounds */
        }
    }
    xSemaphoreGive(s_lock);
    if (r == AS_ADDED || r == AS_HEARTBEAT) {
        s_dirty = true;
    }
}

static void udp_task(void *arg)
{
    while (!edge_alert_net_ready()) {
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(CONFIG_EDGE_ALERT_UDP_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (sock < 0 || bind(sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        ESP_LOGE(TAG, "cannot listen on UDP %d", CONFIG_EDGE_ALERT_UDP_PORT);
        vTaskDelete(NULL);
    }
    ESP_LOGI(TAG, "listening on UDP %d", CONFIG_EDGE_ALERT_UDP_PORT);
    static char buf[512];
    while (true) {
        int n = recv(sock, buf, sizeof(buf) - 1, 0);
        if (n > 0) {
            buf[n] = '\0';
            ingest(buf, (size_t)n);
        }
    }
}

/* ------------------------------------------------------------------ alarm sound */

static void alarm_task(void *arg)
{
    esp_codec_dev_handle_t spk = bsp_audio_codec_speaker_init();
    if (!spk) {
        ESP_LOGE(TAG, "no speaker codec");
        vTaskDelete(NULL);
    }
    esp_codec_dev_set_out_vol(spk, CONFIG_CONSOLE_ALARM_VOLUME);
    esp_codec_dev_sample_info_t fs = { .sample_rate = TONE_RATE, .channel = 2, .bits_per_sample = 16 };
    esp_codec_dev_open(spk, &fs);

    /* 250 ms at 880 Hz then 250 ms at 1320 Hz, stereo, with 5 ms fades to avoid clicks */
    const int n = TONE_RATE / 4;
    int16_t *tone = heap_caps_malloc((size_t)n * 2 * 2 * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    for (int part = 0; part < 2; part++) {
        float f = part ? 1320.0f : 880.0f;
        for (int i = 0; i < n; i++) {
            float env = fminf(1.0f, fminf(i, n - 1 - i) / (TONE_RATE * 0.005f));
            int16_t v = (int16_t)(12000.0f * env * sinf(2.0f * (float)M_PI * f * (float)i / TONE_RATE));
            tone[(part * n + i) * 2] = v;
            tone[(part * n + i) * 2 + 1] = v;
        }
    }
    while (true) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        bool sound = !s_silenced && as_worst_unacked(&s_store) >= 3;
        xSemaphoreGive(s_lock);
        if (sound) {
            esp_codec_dev_write(spk, tone, n * 2 * 2 * sizeof(int16_t));
            vTaskDelay(pdMS_TO_TICKS(300));
        } else {
            vTaskDelay(pdMS_TO_TICKS(200));
        }
    }
}

/* ------------------------------------------------------------------ UI (LVGL 9) */

static lv_obj_t *s_banner, *s_banner_label, *s_status, *s_list, *s_nodes;

static lv_color_t sev_color(int sev)
{
    switch (sev) {
    case 3: return lv_color_hex(0xE53935);
    case 2: return lv_color_hex(0xFB8C00);
    case 1: return lv_color_hex(0x1E88E5);
    default: return lv_color_hex(0x546E7A);
    }
}

static void on_ack(lv_event_t *e)
{
    uint32_t id = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    as_ack(&s_store, id);
    xSemaphoreGive(s_lock);
    s_dirty = true;
}

static void on_ack_all(lv_event_t *e)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    as_ack_all(&s_store);
    xSemaphoreGive(s_lock);
    s_dirty = true;
}

static void on_silence(lv_event_t *e)
{
    s_silenced = true;
    s_dirty = true;
}

static void on_test(lv_event_t *e)
{
    char json[EDGE_ALERT_MAX_JSON];
    edge_alert_t a = { .node = "console-test", .kind = "test", .label = "test alert", .severity = 2,
                       .seq = ++s_local_seq, .uptime_s = now_s(), .value = NAN, .msg = "tap ACK to clear" };
    int n = edge_alert_format(&a, json, sizeof(json));
    if (n > 0) {
        ingest(json, (size_t)n);
    }
}

static lv_obj_t *make_button(lv_obj_t *parent, const char *text, lv_color_t color, lv_event_cb_t cb, void *user)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_style_bg_color(b, color, 0);
    lv_obj_set_style_pad_hor(b, 24, 0);
    lv_obj_set_style_pad_ver(b, 14, 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_24, 0);
    lv_obj_center(l);
    return b;
}

static void build_ui(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x10141A), 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 16, 0);
    lv_obj_set_style_pad_row(scr, 12, 0);

    lv_obj_t *title = lv_label_create(scr);
    lv_label_set_text(title, "Warden console");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_40, 0);
    lv_obj_set_style_text_color(title, lv_color_white(), 0);

    s_status = lv_label_create(scr);
    lv_obj_set_style_text_font(s_status, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(s_status, lv_color_hex(0x90A4AE), 0);

    s_banner = lv_obj_create(scr);
    lv_obj_set_size(s_banner, LV_PCT(100), 110);
    lv_obj_set_style_radius(s_banner, 16, 0);
    lv_obj_set_style_border_width(s_banner, 0, 0);
    s_banner_label = lv_label_create(s_banner);
    lv_obj_set_style_text_font(s_banner_label, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(s_banner_label, lv_color_white(), 0);
    lv_obj_center(s_banner_label);

    lv_obj_t *row = lv_obj_create(scr);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 12, 0);
    make_button(row, "ACK ALL", lv_color_hex(0x43A047), on_ack_all, NULL);
    make_button(row, "SILENCE", lv_color_hex(0x6D4C41), on_silence, NULL);
    make_button(row, "TEST", lv_color_hex(0x37474F), on_test, NULL);

    s_list = lv_obj_create(scr);
    lv_obj_set_width(s_list, LV_PCT(100));
    lv_obj_set_flex_grow(s_list, 1);
    lv_obj_set_style_bg_color(s_list, lv_color_hex(0x1A2029), 0);
    lv_obj_set_style_border_width(s_list, 0, 0);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_list, 10, 0);

    s_nodes = lv_label_create(scr);
    lv_obj_set_width(s_nodes, LV_PCT(100));
    lv_label_set_long_mode(s_nodes, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_nodes, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(s_nodes, lv_color_hex(0xB0BEC5), 0);
}

static void ago(char *buf, size_t len, uint32_t seconds)
{
    if (seconds < 60) {
        snprintf(buf, len, "%" PRIu32 " s ago", seconds);
    } else if (seconds < 3600) {
        snprintf(buf, len, "%" PRIu32 " min ago", seconds / 60);
    } else {
        snprintf(buf, len, "%" PRIu32 " h ago", seconds / 3600);
    }
}

static void refresh(lv_timer_t *t)
{
    static uint32_t last_s;
    uint32_t now = now_s();
    if (!s_dirty && now == last_s) {
        return;
    }
    bool rebuild_list = s_dirty;
    s_dirty = false;
    last_s = now;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    int worst = as_worst_unacked(&s_store);
    int open = as_unacked(&s_store, 0);

    lv_label_set_text_fmt(s_status, "Wi-Fi %s   |   SD %s   |   %d alerts, %d open   |   up %" PRIu32 " min",
                          edge_alert_net_ready() ? "connected" : "connecting...", s_sd_ok ? "logging" : "none",
                          s_store.count, open, now / 60);

    if (worst < 0) {
        lv_obj_set_style_bg_color(s_banner, lv_color_hex(0x2E7D32), 0);
        lv_label_set_text(s_banner_label, LV_SYMBOL_OK "  All clear");
    } else {
        const as_entry_t *top = NULL;
        for (int i = 0; i < s_store.count; i++) {
            const as_entry_t *e = as_get(&s_store, i);
            if (!e->acked && e->a.severity == worst) {
                top = e;
                break;
            }
        }
        lv_obj_set_style_bg_color(s_banner, sev_color(worst), 0);
        lv_label_set_text_fmt(s_banner_label, LV_SYMBOL_WARNING "  %s at %s%s", top ? top->a.label : "alert",
                              top && top->a.msg[0] ? top->a.msg : (top ? top->a.node : "?"),
                              (worst >= 3 && s_silenced) ? "  (silenced)" : "");
    }

    if (rebuild_list) {
        lv_obj_clean(s_list);
        for (int i = 0; i < s_store.count && i < MAX_CARDS; i++) {
            const as_entry_t *e = as_get(&s_store, i);
            lv_obj_t *card = lv_obj_create(s_list);
            lv_obj_set_size(card, LV_PCT(100), LV_SIZE_CONTENT);
            lv_obj_set_style_bg_color(card, e->acked ? lv_color_hex(0x263238) : sev_color(e->a.severity), 0);
            lv_obj_set_style_border_width(card, 0, 0);
            lv_obj_set_style_radius(card, 12, 0);
            lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(card, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_t *l = lv_label_create(card);
            char when[24];
            ago(when, sizeof(when), now - e->received_s);
            lv_label_set_text_fmt(l, "%s  -  %s\n%s  |  %s%s", e->a.label, e->a.msg[0] ? e->a.msg : e->a.kind,
                                  e->a.node, when, e->acked ? "  |  acknowledged" : "");
            lv_obj_set_style_text_font(l, &lv_font_montserrat_24, 0);
            lv_obj_set_style_text_color(l, lv_color_white(), 0);
            lv_obj_set_flex_grow(l, 1);
            if (!e->acked) {
                make_button(card, "ACK", lv_color_hex(0x212121), on_ack, (void *)(uintptr_t)e->id);
            }
        }
        if (s_store.count == 0) {
            lv_obj_t *l = lv_label_create(s_list);
            lv_label_set_text(l, "No alerts yet. Nodes broadcast on UDP port " "47474" " on this Wi-Fi.");
            lv_obj_set_style_text_font(l, &lv_font_montserrat_24, 0);
            lv_obj_set_style_text_color(l, lv_color_hex(0x78909C), 0);
        }
    }

    char nodes[512] = "Nodes:";
    size_t used = strlen(nodes);
    for (int i = 0; i < s_store.n_nodes && used < sizeof(nodes) - 64; i++) {
        const as_node_t *n = &s_store.nodes[i];
        char when[24];
        ago(when, sizeof(when), now - n->last_heard_s);
        used += snprintf(nodes + used, sizeof(nodes) - used, "   %s %s (%s)",
                         as_node_online(n, now, NODE_ONLINE_S) ? LV_SYMBOL_WIFI : LV_SYMBOL_CLOSE, n->name, when);
    }
    if (s_store.n_nodes == 0) {
        snprintf(nodes + used, sizeof(nodes) - used, "   none heard yet");
    }
    lv_label_set_text(s_nodes, nodes);
    xSemaphoreGive(s_lock);
}

void app_main(void)
{
    s_lock = xSemaphoreCreateMutex();
    as_init(&s_store);

    bsp_display_start();
    bsp_display_backlight_on();
    s_sd_ok = bsp_sdcard_mount() == ESP_OK;

    bsp_display_lock(0);
    build_ui();
    lv_timer_create(refresh, 500, NULL);
    bsp_display_unlock();

    edge_alert_net_start(CONFIG_EDGE_ALERT_WIFI_SSID, CONFIG_EDGE_ALERT_WIFI_PASSWORD);
    xTaskCreate(udp_task, "udp", 4096, NULL, 5, NULL);
    xTaskCreate(alarm_task, "alarm", 4096, NULL, 4, NULL);
    ESP_LOGI(TAG, "warden console ready");
}
