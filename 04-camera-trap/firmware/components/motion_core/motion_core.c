#include "motion_core.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

void mc_default_config(mc_config_t *c)
{
    c->diff_threshold = 18;
    c->min_area_frac = 0.004f;
    c->global_change_frac = 0.45f;
    c->confirm_k = 3;
    c->confirm_n = 5;
    c->min_travel = 1.5f;
    c->learn_rate = 0.05f;
    c->learn_rate_motion = 0.005f;
    c->cooldown_frames = 25;
}

bool mc_init(mc_detector_t *d, int w, int h, const mc_config_t *cfg)
{
    if (w <= 0 || h <= 0 || w > MC_MAX_W || h > MC_MAX_H) {
        return false;
    }
    memset(d, 0, sizeof(*d));
    if (cfg) {
        d->cfg = *cfg;
    } else {
        mc_default_config(&d->cfg);
    }
    if (d->cfg.confirm_n > MC_HISTORY) {
        d->cfg.confirm_n = MC_HISTORY;
    }
    d->w = w;
    d->h = h;
    return true;
}

size_t mc_detector_size(void)
{
    return sizeof(mc_detector_t);
}

const char *mc_state_name(mc_state_t s)
{
    static const char *n[] = { "idle", "candidate", "trigger", "cooldown", "lighting" };
    return (s >= MC_IDLE && s <= MC_LIGHTING) ? n[s] : "?";
}

/* median of (luma - background) via a histogram of rounded differences */
static int median_shift(const mc_detector_t *d, const uint8_t *y, int n)
{
    static uint32_t hist[511];
    memset(hist, 0, sizeof(hist));
    for (int i = 0; i < n; i++) {
        int diff = (int)y[i] - (int)lrintf(d->bg[i]);
        hist[diff + 255]++;
    }
    uint32_t half = (uint32_t)n / 2, acc = 0;
    for (int k = 0; k < 511; k++) {
        acc += hist[k];
        if (acc > half) {
            return k - 255;
        }
    }
    return 0;
}

static void reset_background(mc_detector_t *d, const uint8_t *y, int n)
{
    for (int i = 0; i < n; i++) {
        d->bg[i] = (float)y[i];
    }
    d->have_bg = true;
}

void mc_process(mc_detector_t *d, const uint8_t *y, mc_result_t *out)
{
    const int w = d->w, h = d->h, n = w * h;
    memset(out, 0, sizeof(*out));
    d->frames++;

    double sum = 0;
    for (int i = 0; i < n; i++) {
        sum += y[i];
    }
    out->mean_luma = (float)(sum / n);

    if (!d->have_bg) {
        reset_background(d, y, n);
        out->state = MC_IDLE;
        return;
    }

    /* 1. difference after removing the global brightness shift */
    int shift = median_shift(d, y, n);
    out->brightness_shift = shift;
    int changed = 0;
    for (int i = 0; i < n; i++) {
        float diff = (float)y[i] - d->bg[i] - (float)shift;
        uint8_t m = fabsf(diff) > (float)d->cfg.diff_threshold;
        d->mask[i] = m;
        changed += m;
    }
    out->changed_frac = (float)changed / (float)n;

    /* lighting change: most of the image changed at once even after the shift */
    if (out->changed_frac > d->cfg.global_change_frac || abs(shift) > 60) {
        reset_background(d, y, n);
        memset(d->seen, 0, sizeof(d->seen));
        out->state = MC_LIGHTING;
        return;
    }

    /* 2. remove isolated pixels (fewer than 2 changed 8-neighbours) */
    for (int r = 0; r < h; r++) {
        for (int c = 0; c < w; c++) {
            int i = r * w + c;
            if (!d->mask[i]) {
                continue;
            }
            int nb = 0;
            for (int dr = -1; dr <= 1; dr++) {
                for (int dc = -1; dc <= 1; dc++) {
                    int rr = r + dr, cc = c + dc;
                    if ((dr || dc) && rr >= 0 && rr < h && cc >= 0 && cc < w) {
                        nb += d->mask[rr * w + cc] & 1;
                    }
                }
            }
            if (nb < 2) {
                d->mask[i] = 2;   /* mark for removal, keep neighbour counts of others correct */
            }
        }
    }
    for (int i = 0; i < n; i++) {
        if (d->mask[i] == 2) {
            d->mask[i] = 0;
        }
    }

    /* 3. connected components (4-connected), keep the largest */
    memset(d->label, 0, sizeof(uint16_t) * (size_t)n);
    uint16_t next = 0;
    int best_area = 0;
    int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
    double bsx = 0, bsy = 0;
    for (int start = 0; start < n; start++) {
        if (!d->mask[start] || d->label[start]) {
            continue;
        }
        if (next == UINT16_MAX) {
            break;
        }
        uint16_t lab = ++next;
        int sp = 0, area = 0, x0 = w, y0 = h, x1 = -1, y1 = -1;
        double sx = 0, sy = 0;
        d->label[start] = lab;
        d->stack[sp++] = (int16_t)(start % w);
        d->stack[sp++] = (int16_t)(start / w);
        while (sp) {
            int r = d->stack[--sp];
            int c = d->stack[--sp];
            area++;
            sx += c;
            sy += r;
            x0 = c < x0 ? c : x0;
            x1 = c > x1 ? c : x1;
            y0 = r < y0 ? r : y0;
            y1 = r > y1 ? r : y1;
            const int nr[4] = { r - 1, r + 1, r, r }, nc[4] = { c, c, c - 1, c + 1 };
            for (int k = 0; k < 4; k++) {
                if (nr[k] < 0 || nr[k] >= h || nc[k] < 0 || nc[k] >= w) {
                    continue;
                }
                int j = nr[k] * w + nc[k];
                if (d->mask[j] && !d->label[j]) {
                    d->label[j] = lab;
                    d->stack[sp++] = (int16_t)nc[k];
                    d->stack[sp++] = (int16_t)nr[k];
                }
            }
        }
        if (area > best_area) {
            best_area = area;
            bx0 = x0; by0 = y0; bx1 = x1; by1 = y1;
            bsx = sx; bsy = sy;
        }
    }
    out->blob_area = best_area;
    if (best_area) {
        out->bx0 = bx0; out->by0 = by0; out->bx1 = bx1; out->by1 = by1;
        out->cx = (float)(bsx / best_area);
        out->cy = (float)(bsy / best_area);
    }

    /* 4. background update: fast where nothing moves, slow under changed pixels */
    for (int i = 0; i < n; i++) {
        float a = d->mask[i] ? d->cfg.learn_rate_motion : d->cfg.learn_rate;
        d->bg[i] += a * ((float)y[i] - d->bg[i]);
    }

    /* 5. confirmation: present in K of the last N frames and moving */
    bool present = best_area >= (int)(d->cfg.min_area_frac * (float)n + 0.5f) && best_area >= 3;
    d->seen[d->hist_pos] = present;
    d->hist_cx[d->hist_pos] = out->cx;
    d->hist_cy[d->hist_pos] = out->cy;
    int count = 0;
    float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
    for (int k = 0; k < d->cfg.confirm_n; k++) {
        int idx = (d->hist_pos - k + MC_HISTORY) % MC_HISTORY;
        if (d->seen[idx]) {
            count++;
            minx = d->hist_cx[idx] < minx ? d->hist_cx[idx] : minx;
            maxx = d->hist_cx[idx] > maxx ? d->hist_cx[idx] : maxx;
            miny = d->hist_cy[idx] < miny ? d->hist_cy[idx] : miny;
            maxy = d->hist_cy[idx] > maxy ? d->hist_cy[idx] : maxy;
        }
    }
    d->hist_pos = (d->hist_pos + 1) % MC_HISTORY;
    float travel = count ? sqrtf((maxx - minx) * (maxx - minx) + (maxy - miny) * (maxy - miny)) : 0.0f;

    if (d->cooldown > 0) {
        d->cooldown--;
        out->state = MC_COOLDOWN;
    } else if (count >= d->cfg.confirm_k && travel >= d->cfg.min_travel) {
        out->state = MC_TRIGGER;
        d->cooldown = d->cfg.cooldown_frames;
    } else if (present) {
        out->state = MC_CANDIDATE;
    } else {
        out->state = MC_IDLE;
    }
}

void mc_rgb565_to_grid(const uint16_t *rgb, int width, int height, int stride_px, uint8_t *grid, int gw, int gh)
{
    /* average a 4x4 sub-sample of every cell; BT.601 luma from RGB565 */
    for (int gy = 0; gy < gh; gy++) {
        int y0 = gy * height / gh, y1 = (gy + 1) * height / gh;
        for (int gx = 0; gx < gw; gx++) {
            int x0 = gx * width / gw, x1 = (gx + 1) * width / gw;
            uint32_t acc = 0, cnt = 0;
            for (int s = 0; s < 4; s++) {
                int yy = y0 + (y1 - y0) * (2 * s + 1) / 8;
                for (int t = 0; t < 4; t++) {
                    int xx = x0 + (x1 - x0) * (2 * t + 1) / 8;
                    uint16_t p = rgb[(size_t)yy * stride_px + xx];
                    uint32_t r = (p >> 11) << 3, g = ((p >> 5) & 0x3F) << 2, b = (p & 0x1F) << 3;
                    acc += (77 * r + 150 * g + 29 * b) >> 8;
                    cnt++;
                }
            }
            grid[gy * gw + gx] = (uint8_t)(acc / cnt);
        }
    }
}
