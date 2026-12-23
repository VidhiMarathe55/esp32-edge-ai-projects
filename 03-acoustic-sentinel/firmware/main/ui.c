#include "ui.h"
#include <stdio.h>
#include <string.h>

static uint16_t label_color(sd_label_t l)
{
    switch (l) {
    case SD_LABEL_SCREAM: return GFX_RED;
    case SD_LABEL_GLASS:  return GFX_ORANGE;
    case SD_LABEL_BANG:   return GFX_YELLOW;
    default:              return GFX_GREY;
    }
}

static const char *label_text(sd_label_t l)
{
    switch (l) {
    case SD_LABEL_SCREAM: return "SCREAM";
    case SD_LABEL_GLASS:  return "GLASS BREAK";
    case SD_LABEL_BANG:   return "BANG";
    case SD_LABEL_OTHER:  return "loud sound";
    default:              return "-";
    }
}

void ui_draw(gfx_fb_t *fb, const ui_state_t *s)
{
    char txt[48];
    gfx_fill(fb, GFX_DARK);

    /* status bar */
    gfx_rect(fb, 0, 0, fb->width, 16, GFX_RGB(40, 44, 52));
    gfx_text(fb, 4, 4, "ACOUSTIC SENTINEL", GFX_CYAN, 1);
    snprintf(txt, sizeof(txt), "%s %s", s->wifi_ok ? "WiFi" : "----", s->sd_ok ? "SD" : "--");
    gfx_text(fb, fb->width - gfx_text_width(txt, 1) - 4, 4, txt, s->wifi_ok ? GFX_GREEN : GFX_GREY, 1);

    /* spectrum: 16 bands, -90..-10 dBFS, floor drawn as a line */
    const int top = 22, h = 96, bw = (fb->width - 8) / SD_BANDS;
    for (int b = 0; b < SD_BANDS; b++) {
        float f = (s->bands_db[b] + 90.0f) / 80.0f;
        f = f < 0 ? 0 : (f > 1 ? 1 : f);
        int bh = (int)(f * h);
        uint16_t c = f > 0.75f ? GFX_RED : (f > 0.5f ? GFX_ORANGE : GFX_GREEN);
        gfx_rect(fb, 4 + b * bw, top + h - bh, bw - 2, bh, c);
    }
    gfx_text(fb, 4, top + h + 3, "100 Hz", GFX_GREY, 1);
    gfx_text(fb, fb->width - gfx_text_width("8 kHz", 1) - 4, top + h + 3, "8 kHz", GFX_GREY, 1);

    snprintf(txt, sizeof(txt), "level %4.0f dBFS  floor %4.0f", s->level_db, s->floor_db);
    gfx_text(fb, 4, 134, txt, GFX_WHITE, 1);

    /* recent events */
    gfx_text(fb, 4, 150, "recent events", GFX_GREY, 1);
    for (int i = 0; i < s->n_events && i < UI_MAX_EVENTS; i++) {
        const ui_event_t *e = &s->events[i];
        uint32_t ago = s->now_s >= e->at_s ? s->now_s - e->at_s : 0;
        if (ago < 60) {
            snprintf(txt, sizeof(txt), "%-11s +%2.0f dB %3lus ago", label_text(e->label), e->peak_rel_db, (unsigned long)ago);
        } else {
            snprintf(txt, sizeof(txt), "%-11s +%2.0f dB %3lum ago", label_text(e->label), e->peak_rel_db,
                     (unsigned long)(ago / 60));
        }
        gfx_rect(fb, 4, 163 + i * 14, 4, 9, label_color(e->label));
        gfx_text(fb, 12, 164 + i * 14, txt, GFX_WHITE, 1);
    }
    if (s->n_events == 0) {
        gfx_text(fb, 12, 164, "none yet", GFX_GREY, 1);
    }
    snprintf(txt, sizeof(txt), "clips saved: %lu", (unsigned long)s->clips_saved);
    gfx_text(fb, 4, 228, txt, GFX_GREY, 1);

    /* alarm banner */
    if (s->banner && s->n_events > 0) {
        const ui_event_t *e = &s->events[0];
        uint16_t c = label_color(e->label);
        gfx_rect(fb, 10, 40, fb->width - 20, 90, c);
        gfx_frame(fb, 10, 40, fb->width - 20, 90, GFX_WHITE);
        const char *t = label_text(e->label);
        int sc = strlen(t) > 8 ? 2 : 3;
        gfx_text(fb, (fb->width - gfx_text_width(t, sc)) / 2, 56, t, GFX_BLACK, sc);
        gfx_text(fb, (fb->width - gfx_text_width("alert sent", 1)) / 2, 92, s->wifi_ok ? "alert sent" : "no Wi-Fi",
                 GFX_BLACK, 1);
        gfx_text(fb, (fb->width - gfx_text_width("press ENTER to clear", 1)) / 2, 110, "press ENTER to clear",
                 GFX_BLACK, 1);
    }
}
