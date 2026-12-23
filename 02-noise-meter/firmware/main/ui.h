/* Noise meter screen layout. Portable (gfx + noise_core only) so it can be rendered on a PC. */
#pragma once

#include "gfx.h"
#include "noise_core.h"

#define UI_HISTORY_LEN 60   /* one value per second */

typedef struct {
    float level_db;          /* LAeq,1s */
    float leq_interval_db;   /* LAeq of the last log interval */
    float limit_db;          /* loud limit */
    float busy_db;
    na_zone_t zone;
    bool alarm;
    bool light_enabled;
    bool sd_ok;
    float history[UI_HISTORY_LEN];  /* oldest first */
    na_zone_t history_zone[UI_HISTORY_LEN];
} ui_state_t;

void ui_draw(gfx_fb_t *fb, const ui_state_t *s);
