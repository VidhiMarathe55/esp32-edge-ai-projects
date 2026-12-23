/* Renders the sentinel screen on a PC (same ui.c and gfx.c as the firmware) to PPM images. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ui.h"

static void save(const gfx_fb_t *fb, const char *path)
{
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6\n%d %d\n255\n", fb->width, fb->height);
    for (int i = 0; i < fb->width * fb->height; i++) {
        uint16_t c = fb->px[i];
        unsigned char rgb[3] = { (unsigned char)((c >> 11) << 3), (unsigned char)(((c >> 5) & 0x3F) << 2),
                                 (unsigned char)((c & 0x1F) << 3) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    static uint16_t px[240 * 240];
    gfx_fb_t fb = { px, 240, 240 };
    ui_state_t s;
    memset(&s, 0, sizeof(s));
    for (int b = 0; b < SD_BANDS; b++) {
        s.bands_db[b] = -70 + 30 * expf(-(b - 7) * (b - 7) / 8.0f);
    }
    s.level_db = -31;
    s.floor_db = -58;
    s.now_s = 4000;
    s.wifi_ok = true;
    s.sd_ok = true;
    s.clips_saved = 3;
    s.n_events = 4;
    s.events[0] = (ui_event_t){ SD_LABEL_SCREAM, 41, 3996 };
    s.events[1] = (ui_event_t){ SD_LABEL_OTHER, 18, 3900 };
    s.events[2] = (ui_event_t){ SD_LABEL_BANG, 35, 3300 };
    s.events[3] = (ui_event_t){ SD_LABEL_GLASS, 38, 1800 };
    char path[512];
    ui_draw(&fb, &s);
    snprintf(path, sizeof(path), "%s/ui_idle.ppm", dir);
    save(&fb, path);
    s.banner = true;
    ui_draw(&fb, &s);
    snprintf(path, sizeof(path), "%s/ui_alarm.ppm", dir);
    save(&fb, path);
    return 0;
}
