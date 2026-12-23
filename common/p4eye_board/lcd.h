/*
 * ST7789 240x240 LCD on the ESP32-P4X-EYE, driven with the esp_lcd component
 * that ships with ESP-IDF, plus PWM backlight on LEDC.
 */
#pragma once

#include "esp_err.h"
#include "gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Powers the LCD rail, sets up SPI and the panel, and allocates a framebuffer. */
esp_err_t lcd_init(void);
/* The framebuffer to draw into with gfx_*; call lcd_flush() to show it. */
gfx_fb_t *lcd_fb(void);
/* Sends the whole framebuffer to the panel (blocking). */
esp_err_t lcd_flush(void);
/* Backlight brightness 0..100 %. */
esp_err_t lcd_backlight(int percent);

#ifdef __cplusplus
}
#endif
