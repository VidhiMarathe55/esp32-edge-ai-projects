/* Renders the noise meter screen on a PC (same ui.c and gfx.c as the firmware) to a PPM image. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui.h"

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "ui_preview.ppm";
    float level = argc > 2 ? (float)atof(argv[2]) : 58.0f;
    int alarm = argc > 3 ? atoi(argv[3]) : 1;
    static uint16_t px[240 * 240];
    gfx_fb_t fb = { px, 240, 240 };
    ui_state_t s;
    memset(&s, 0, sizeof(s));
    s.level_db = level;
    s.limit_db = 55;
    s.busy_db = 45;
    s.leq_interval_db = 51.3f;
    s.zone = level >= 55 ? NA_LOUD : (level >= 45 ? NA_BUSY : NA_QUIET);
    s.alarm = alarm;
    s.light_enabled = true;
    s.sd_ok = true;
    for (int i = 0; i < UI_HISTORY_LEN; i++) {
        float v = 40 + 6 * sinf(i * 0.3f) + (i > 40 ? (float)(i - 40) * 0.9f : 0);
        s.history[i] = v;
        s.history_zone[i] = v >= 55 ? NA_LOUD : (v >= 45 ? NA_BUSY : NA_QUIET);
    }
    ui_draw(&fb, &s);
    FILE *f = fopen(out, "wb");
    fprintf(f, "P6\n240 240\n255\n");
    for (int i = 0; i < 240 * 240; i++) {
        uint16_t c = px[i];
        unsigned char rgb[3] = { (unsigned char)((c >> 11) << 3), (unsigned char)(((c >> 5) & 0x3F) << 2),
                                 (unsigned char)((c & 0x1F) << 3) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    return 0;
}
