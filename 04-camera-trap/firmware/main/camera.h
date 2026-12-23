/* OV2710 MIPI-CSI camera on the ESP32-P4X-EYE through esp_video (V4L2-style API). */
#pragma once

#include <stdint.h>
#include "esp_err.h"

typedef struct {
    uint16_t *rgb565;      /* frame pixels, valid until camera_release() */
    uint32_t width, height;
    uint32_t bytes;
    int index;             /* buffer index, internal */
} camera_frame_t;

/* Initialises SCCB/I2C, XCLK, the sensor and the ISP, and starts streaming RGB565. */
esp_err_t camera_start(uint32_t width, uint32_t height);
/* Blocks until the next frame. */
esp_err_t camera_grab(camera_frame_t *f);
void camera_release(const camera_frame_t *f);
