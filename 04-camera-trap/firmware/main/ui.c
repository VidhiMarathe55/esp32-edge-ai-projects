#include "ui.h"
#include <stdio.h>

#define TH_W 240
#define TH_H 135
#define TH_Y 18

static uint16_t state_color(mc_state_t st)
{
    switch (st) {
    case MC_TRIGGER:   return GFX_RED;
    case MC_COOLDOWN:  return GFX_ORANGE;
    case MC_CANDIDATE: return GFX_YELLOW;
    case MC_LIGHTING:  return GFX_CYAN;
    default:           return GFX_GREEN;
    }
}

void ui_draw(gfx_fb_t *fb, const ui_state_t *s)
{
    char txt[48];
    gfx_fill(fb, GFX_DARK);

    /* status bar */
    gfx_rect(fb, 0, 0, fb->width, 16, GFX_RGB(40, 44, 52));
    gfx_text(fb, 4, 4, "CAMERA TRAP", GFX_CYAN, 1);
    snprintf(txt, sizeof(txt), "%s%s %s %s", s->night ? "NIGHT" : "DAY", s->ir_on ? "+IR" : "", s->sd_ok ? "SD" : "--",
             s->wifi_ok ? "WiFi" : "----");
    gfx_text(fb, fb->width - gfx_text_width(txt, 1) - 4, 4, txt, GFX_WHITE, 1);

    /* thumbnail (nearest neighbour) */
    if (s->frame && s->frame_w > 0 && s->frame_h > 0) {
        for (int y = 0; y < TH_H; y++) {
            const uint16_t *row = s->frame + (size_t)(y * s->frame_h / TH_H) * s->frame_w;
            uint16_t *dst = fb->px + (size_t)(TH_Y + y) * fb->width;
            for (int x = 0; x < TH_W; x++) {
                dst[x] = row[x * s->frame_w / TH_W];
            }
        }
    } else {
        gfx_rect(fb, 0, TH_Y, TH_W, TH_H, GFX_BLACK);
        gfx_text(fb, 70, TH_Y + 62, "no camera", GFX_GREY, 2);
    }

    /* motion box, mapped from grid cells to the thumbnail */
    const mc_result_t *m = &s->motion;
    if (m->blob_area > 0 && s->grid_w > 0 && s->grid_h > 0) {
        int x0 = m->bx0 * TH_W / s->grid_w, x1 = (m->bx1 + 1) * TH_W / s->grid_w;
        int y0 = TH_Y + m->by0 * TH_H / s->grid_h, y1 = TH_Y + (m->by1 + 1) * TH_H / s->grid_h;
        uint16_t c = state_color(m->state);
        gfx_frame(fb, x0, y0, x1 - x0, y1 - y0, c);
        gfx_frame(fb, x0 + 1, y0 + 1, x1 - x0 - 2, y1 - y0 - 2, c);
    }

    /* state line */
    int y = TH_Y + TH_H + 6;
    gfx_rect(fb, 0, y - 2, fb->width, 20, state_color(m->state));
    snprintf(txt, sizeof(txt), "%s", m->state == MC_TRIGGER ? "CAPTURING" : mc_state_name(m->state));
    gfx_text(fb, 6, y + 2, txt, GFX_BLACK, 2);
    snprintf(txt, sizeof(txt), "%4.1f fps", s->fps);
    gfx_text(fb, fb->width - gfx_text_width(txt, 1) - 6, y + 6, txt, GFX_BLACK, 1);

    y += 24;
    snprintf(txt, sizeof(txt), "events %lu   photos %lu", (unsigned long)s->events, (unsigned long)s->captures);
    gfx_text(fb, 4, y, txt, GFX_WHITE, 1);
    snprintf(txt, sizeof(txt), "changed %4.1f%%  blob %d  luma %3.0f", m->changed_frac * 100.0f, m->blob_area, m->mean_luma);
    gfx_text(fb, 4, y + 13, txt, GFX_GREY, 1);
    snprintf(txt, sizeof(txt), "SD free %lu MiB", (unsigned long)s->sd_free_mib);
    gfx_text(fb, 4, y + 26, txt, GFX_GREY, 1);
}
