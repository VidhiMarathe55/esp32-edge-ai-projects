/* Renders the camera trap screen on a PC (same ui.c and gfx.c as the firmware) to a PPM image. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui.h"

#define FW 320
#define FH 180

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "ui_preview.ppm";
    static uint16_t frame[FW * FH];
    /* synthetic IR night frame: dark ground texture plus a bright animal */
    srand(1);
    for (int y = 0; y < FH; y++) {
        for (int x = 0; x < FW; x++) {
            float v = 50 + 18 * sinf(x * 0.07f) * cosf(y * 0.09f) + (rand() % 9);
            float dx = (x - 190) / 34.0f, dy = (y - 104) / 16.0f;
            if (dx * dx + dy * dy < 1) {
                v = 170 + 20 * dy;
            }
            int g = (int)v;
            frame[y * FW + x] = GFX_RGB(g, g, g);
        }
    }
    static uint16_t px[240 * 240];
    gfx_fb_t fb = { px, 240, 240 };
    ui_state_t s;
    memset(&s, 0, sizeof(s));
    s.frame = frame;
    s.frame_w = FW;
    s.frame_h = FH;
    s.grid_w = 96;
    s.grid_h = 54;
    s.motion = (mc_result_t){ .state = MC_TRIGGER, .blob_area = 140, .bx0 = 47, .by0 = 26, .bx1 = 67, .by1 = 36,
                              .cx = 57, .cy = 31, .changed_frac = 0.031f, .mean_luma = 38 };
    s.captures = 12;
    s.events = 4;
    s.fps = 24.6f;
    s.night = true;
    s.ir_on = true;
    s.sd_ok = true;
    s.wifi_ok = true;
    s.sd_free_mib = 29870;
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
