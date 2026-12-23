#include "ui.h"
#include <stdio.h>

#define DB_MIN 30.0f
#define DB_MAX 90.0f

static uint16_t zone_color(na_zone_t z)
{
    return z == NA_LOUD ? GFX_RED : (z == NA_BUSY ? GFX_ORANGE : GFX_GREEN);
}

static int db_to_x(float db, int x, int w)
{
    float f = (db - DB_MIN) / (DB_MAX - DB_MIN);
    f = f < 0 ? 0 : (f > 1 ? 1 : f);
    return x + (int)(f * (float)(w - 1));
}

void ui_draw(gfx_fb_t *fb, const ui_state_t *s)
{
    char txt[40];
    uint16_t zc = zone_color(s->zone);
    gfx_fill(fb, GFX_DARK);

    /* Zone banner */
    gfx_rect(fb, 0, 0, fb->width, 36, zc);
    const char *msg = s->alarm ? "PLEASE KEEP IT DOWN" : na_zone_name(s->zone);
    int scale = s->alarm ? 1 : 3;
    int tw = gfx_text_width(msg, scale);
    gfx_text(fb, (fb->width - tw) / 2, s->alarm ? 14 : 8, msg, GFX_BLACK, scale);
    if (s->alarm) {
        gfx_text(fb, (fb->width - gfx_text_width("(too loud for 5 s)", 1)) / 2, 25, "(too loud for 5 s)", GFX_BLACK, 1);
    }

    /* Big level */
    snprintf(txt, sizeof(txt), "%2.0f", s->level_db < 0 ? 0.0f : s->level_db);
    tw = gfx_text_width(txt, 7);
    gfx_text(fb, (fb->width - tw - 40) / 2, 50, txt, GFX_WHITE, 7);
    gfx_text(fb, (fb->width + tw - 40) / 2 + 6, 82, "dBA", GFX_GREY, 2);

    /* Level bar with busy and loud markers */
    const int bx = 10, by = 112, bw = fb->width - 20, bh = 14;
    gfx_hbar(fb, bx, by, bw, bh, (s->level_db - DB_MIN) / (DB_MAX - DB_MIN), zc, GFX_RGB(50, 54, 62));
    gfx_rect(fb, db_to_x(s->busy_db, bx, bw), by - 4, 2, bh + 8, GFX_ORANGE);
    gfx_rect(fb, db_to_x(s->limit_db, bx, bw), by - 4, 2, bh + 8, GFX_RED);
    gfx_text(fb, bx, by + bh + 4, "30", GFX_GREY, 1);
    gfx_text(fb, bx + bw - 12, by + bh + 4, "90", GFX_GREY, 1);

    /* Last 60 s */
    const int hx = 0, hy = 148, hh = 50;
    gfx_text(fb, 4, hy - 10, "last 60 s", GFX_GREY, 1);
    gfx_frame(fb, hx, hy, fb->width, hh, GFX_RGB(60, 64, 72));
    int col_w = fb->width / UI_HISTORY_LEN;
    for (int i = 0; i < UI_HISTORY_LEN; i++) {
        float f = (s->history[i] - DB_MIN) / (DB_MAX - DB_MIN);
        f = f < 0 ? 0 : (f > 1 ? 1 : f);
        int h = (int)(f * (hh - 2));
        gfx_rect(fb, hx + i * col_w + 1, hy + hh - 1 - h, col_w - 1, h, zone_color(s->history_zone[i]));
    }
    int ly = hy + hh - 1 - (int)((s->limit_db - DB_MIN) / (DB_MAX - DB_MIN) * (hh - 2));
    gfx_rect(fb, 0, ly, fb->width, 1, GFX_RED);

    /* Footer */
    snprintf(txt, sizeof(txt), "limit %.0f  Leq1m %.1f", s->limit_db, s->leq_interval_db);
    gfx_text(fb, 4, 206, txt, GFX_WHITE, 1);
    snprintf(txt, sizeof(txt), "light %s   SD %s", s->light_enabled ? "on" : "off", s->sd_ok ? "logging" : "none");
    gfx_text(fb, 4, 220, txt, GFX_GREY, 1);
}
