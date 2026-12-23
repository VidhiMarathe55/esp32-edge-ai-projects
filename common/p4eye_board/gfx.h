/*
 * Tiny RGB565 framebuffer drawing helpers. Plain C with no ESP-IDF
 * dependency, so the same code can be compiled on a PC to render previews.
 */
#pragma once

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t *px;   /* width * height pixels, RGB565, native endianness */
    int width;
    int height;
} gfx_fb_t;

#define GFX_RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

#define GFX_BLACK   GFX_RGB(0, 0, 0)
#define GFX_WHITE   GFX_RGB(255, 255, 255)
#define GFX_RED     GFX_RGB(230, 40, 40)
#define GFX_GREEN   GFX_RGB(40, 200, 80)
#define GFX_BLUE    GFX_RGB(40, 90, 230)
#define GFX_YELLOW  GFX_RGB(250, 210, 40)
#define GFX_ORANGE  GFX_RGB(250, 140, 30)
#define GFX_GREY    GFX_RGB(110, 110, 110)
#define GFX_DARK    GFX_RGB(25, 28, 34)
#define GFX_CYAN    GFX_RGB(40, 200, 220)

void gfx_fill(gfx_fb_t *fb, uint16_t color);
void gfx_rect(gfx_fb_t *fb, int x, int y, int w, int h, uint16_t color);
void gfx_frame(gfx_fb_t *fb, int x, int y, int w, int h, uint16_t color);
/* Draws one character with the 5x7 font, scaled by `scale`. Returns the x advance. */
int  gfx_char(gfx_fb_t *fb, int x, int y, char c, uint16_t color, int scale);
/* Draws a string; '\n' starts a new line. Returns the width of the longest line. */
int  gfx_text(gfx_fb_t *fb, int x, int y, const char *s, uint16_t color, int scale);
int  gfx_text_width(const char *s, int scale);
/* Horizontal bar filled to `fraction` (0..1) with `color`, empty part in `bg`. */
void gfx_hbar(gfx_fb_t *fb, int x, int y, int w, int h, float fraction, uint16_t color, uint16_t bg);

#ifdef __cplusplus
}
#endif
