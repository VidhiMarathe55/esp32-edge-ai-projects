#include "gfx.h"
#include "font5x7.h"

static inline void put_px(gfx_fb_t *fb, int x, int y, uint16_t c)
{
    if (x >= 0 && y >= 0 && x < fb->width && y < fb->height) {
        fb->px[(size_t)y * fb->width + x] = c;
    }
}

void gfx_fill(gfx_fb_t *fb, uint16_t color)
{
    size_t n = (size_t)fb->width * fb->height;
    for (size_t i = 0; i < n; i++) {
        fb->px[i] = color;
    }
}

void gfx_rect(gfx_fb_t *fb, int x, int y, int w, int h, uint16_t color)
{
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w > fb->width ? fb->width : x + w;
    int y1 = y + h > fb->height ? fb->height : y + h;
    for (int yy = y0; yy < y1; yy++) {
        uint16_t *row = fb->px + (size_t)yy * fb->width;
        for (int xx = x0; xx < x1; xx++) {
            row[xx] = color;
        }
    }
}

void gfx_frame(gfx_fb_t *fb, int x, int y, int w, int h, uint16_t color)
{
    gfx_rect(fb, x, y, w, 1, color);
    gfx_rect(fb, x, y + h - 1, w, 1, color);
    gfx_rect(fb, x, y, 1, h, color);
    gfx_rect(fb, x + w - 1, y, 1, h, color);
}

int gfx_char(gfx_fb_t *fb, int x, int y, char c, uint16_t color, int scale)
{
    if (scale < 1) {
        scale = 1;
    }
    if (c < FONT5X7_FIRST || c > FONT5X7_LAST) {
        c = '?';
    }
    const uint8_t *glyph = &font5x7[(c - FONT5X7_FIRST) * FONT5X7_WIDTH];
    for (int col = 0; col < FONT5X7_WIDTH; col++) {
        uint8_t bits = glyph[col];
        for (int row = 0; row < FONT5X7_HEIGHT; row++) {
            if (bits & (1u << row)) {
                if (scale == 1) {
                    put_px(fb, x + col, y + row, color);
                } else {
                    gfx_rect(fb, x + col * scale, y + row * scale, scale, scale, color);
                }
            }
        }
    }
    return (FONT5X7_WIDTH + 1) * scale;
}

int gfx_text(gfx_fb_t *fb, int x, int y, const char *s, uint16_t color, int scale)
{
    int cx = x, widest = 0;
    for (; *s; s++) {
        if (*s == '\n') {
            if (cx - x > widest) {
                widest = cx - x;
            }
            cx = x;
            y += (FONT5X7_HEIGHT + 2) * scale;
            continue;
        }
        cx += gfx_char(fb, cx, y, *s, color, scale);
    }
    return (cx - x > widest) ? cx - x : widest;
}

int gfx_text_width(const char *s, int scale)
{
    int n = 0, widest = 0;
    for (; *s; s++) {
        if (*s == '\n') {
            widest = n > widest ? n : widest;
            n = 0;
        } else {
            n++;
        }
    }
    widest = n > widest ? n : widest;
    return widest * (FONT5X7_WIDTH + 1) * (scale < 1 ? 1 : scale);
}

void gfx_hbar(gfx_fb_t *fb, int x, int y, int w, int h, float fraction, uint16_t color, uint16_t bg)
{
    if (fraction < 0.0f) {
        fraction = 0.0f;
    }
    if (fraction > 1.0f) {
        fraction = 1.0f;
    }
    int filled = (int)(fraction * (float)w + 0.5f);
    gfx_rect(fb, x, y, filled, h, color);
    gfx_rect(fb, x + filled, y, w - filled, h, bg);
}
