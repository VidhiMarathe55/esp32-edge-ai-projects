/* Camera trap screen: live thumbnail, motion box, counters. Portable so it can be rendered on a PC. */
#pragma once

#include "gfx.h"
#include "motion_core.h"

typedef struct {
    const uint16_t *frame;      /* RGB565 camera frame (may be NULL) */
    int frame_w, frame_h;
    int grid_w, grid_h;         /* motion grid size, to map the box */
    mc_result_t motion;
    uint32_t captures;          /* photos saved since boot */
    uint32_t events;            /* trigger events since boot */
    float fps;
    bool night, ir_on, sd_ok, wifi_ok;
    uint32_t sd_free_mib;
} ui_state_t;

void ui_draw(gfx_fb_t *fb, const ui_state_t *s);
