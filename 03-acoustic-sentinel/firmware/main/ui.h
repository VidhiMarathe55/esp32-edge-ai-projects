/* Acoustic sentinel screen. Portable (gfx + sentinel_dsp only) so it can be rendered on a PC. */
#pragma once

#include "gfx.h"
#include "sentinel_dsp.h"

#define UI_MAX_EVENTS 4

typedef struct {
    sd_label_t label;
    float peak_rel_db;
    uint32_t at_s;          /* uptime when it happened */
} ui_event_t;

typedef struct {
    float bands_db[SD_BANDS];
    float level_db, floor_db;
    ui_event_t events[UI_MAX_EVENTS];  /* newest first */
    int n_events;
    uint32_t now_s;
    bool banner;            /* show the big alarm banner for events[0] */
    bool wifi_ok, sd_ok;
    uint32_t clips_saved;
} ui_state_t;

void ui_draw(gfx_fb_t *fb, const ui_state_t *s);
