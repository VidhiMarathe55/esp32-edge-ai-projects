/*
 * Small drivers for the other ESP32-P4X-EYE board parts, written against the
 * drivers that ship with ESP-IDF (no board support package needed).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---------- Fill light (white LED, PWM) ---------- */
esp_err_t fill_light_init(void);
esp_err_t fill_light_set(int percent);   /* 0..100 */

/* ---------- PDM microphone ---------- */
/* Starts a mono 16-bit PDM receive channel at `sample_rate_hz` (16000 is a good default). */
esp_err_t mic_init(uint32_t sample_rate_hz);
/* Reads up to `n` samples; returns how many were read within `timeout_ms`. */
size_t mic_read(int16_t *samples, size_t n, uint32_t timeout_ms);

/* ---------- microSD ---------- */
#define SDCARD_MOUNT_POINT "/sdcard"
esp_err_t sdcard_mount(void);
bool sdcard_is_mounted(void);
/* Card capacity in MiB (0 if not mounted). */
uint32_t sdcard_capacity_mib(void);

/* ---------- Rotary encoder and buttons ---------- */
esp_err_t encoder_init(void);
int  encoder_count(void);          /* signed detent count since init */
bool encoder_pressed(void);
esp_err_t buttons_init(void);
/* Bit i set when button i is held: 0=BTN_1, 1=PREV, 2=NEXT, 3=ENTER */
uint32_t buttons_state(void);
#define BUTTONS_COUNT 4
const char *button_name(int index);

/* ---------- Battery ---------- */
esp_err_t battery_init(void);
/* Battery voltage in mV, or -1 on error. */
int battery_mv(void);

#ifdef __cplusplus
}
#endif
