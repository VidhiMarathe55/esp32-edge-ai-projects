/*
 * Edge alert: one small JSON message that every node (camera trap, acoustic
 * sentinel, ...) broadcasts over UDP on the local Wi-Fi, and that the Tab5
 * warden console listens for.
 *
 *   {"v":1,"node":"sentinel-01","kind":"sound","label":"scream","sev":3,"seq":12,
 *    "up":3600,"val":-14.2,"unit":"dBFS","msg":"hostel B corridor"}
 *
 * edge_alert_format() is plain C (unit-tested on a PC); the network half
 * (edge_alert_net.c) uses ESP-IDF Wi-Fi, which on the ESP32-P4 runs on the
 * on-board ESP32-C6 through esp_wifi_remote / esp_hosted.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EDGE_ALERT_VERSION      1
#define EDGE_ALERT_DEFAULT_PORT 47474
#define EDGE_ALERT_MAX_JSON     320

typedef struct {
    const char *node;     /* who sent it, e.g. "trap-gate-2" */
    const char *kind;     /* "sound", "motion", "heartbeat", ... */
    const char *label;    /* "scream", "animal", ... */
    int severity;         /* 0 info .. 3 critical */
    uint32_t seq;         /* increases by one per alert; receivers drop duplicates */
    uint32_t uptime_s;
    float value;          /* optional number, e.g. a level */
    const char *unit;     /* unit of value, may be NULL */
    const char *msg;      /* free text, may be NULL */
} edge_alert_t;

/* Writes the JSON into buf. Returns its length, or -1 if it did not fit. */
int edge_alert_format(const edge_alert_t *a, char *buf, size_t len);

#ifdef ESP_PLATFORM
#include "esp_err.h"
/* Starts Wi-Fi in station mode and keeps reconnecting in the background. */
esp_err_t edge_alert_net_start(const char *ssid, const char *password);
bool edge_alert_net_ready(void);
/* Broadcasts the alert to the LAN (sent 3 times, 80 ms apart, since UDP may drop one). */
esp_err_t edge_alert_send(const edge_alert_t *a);
#endif

#ifdef __cplusplus
}
#endif
