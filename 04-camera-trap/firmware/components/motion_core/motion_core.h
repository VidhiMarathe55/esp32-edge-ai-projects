/*
 * Motion trigger for a camera trap, on a small luma grid (e.g. 96 x 54).
 * Plain C99 with no ESP-IDF dependency; the firmware and the PC tests share it.
 *
 * Per frame:
 *   1. compare with a running-average background, after removing any global brightness
 *      shift (clouds, auto-exposure)
 *   2. threshold, then drop isolated pixels (needs 2+ changed neighbours)
 *   3. connected components -> largest blob (area, bounding box, centroid)
 *   4. decide: a blob big enough, present in K of the last N frames and actually moving
 *      triggers a capture; a sudden change over most of the image (lights switched on)
 *      resets the background instead
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MC_MAX_W 160
#define MC_MAX_H 120
#define MC_HISTORY 8

typedef struct {
    uint8_t diff_threshold;     /* luma change that counts, after brightness compensation (default 18) */
    float min_area_frac;        /* smallest blob as a fraction of the grid (default 0.004) */
    float global_change_frac;   /* above this fraction changed -> lighting change (default 0.45) */
    int confirm_k, confirm_n;   /* blob present in K of the last N frames (default 3 of 5) */
    float min_travel;           /* centroid must move this many grid cells over those frames (default 1.5) */
    float learn_rate;           /* background update rate when idle (default 0.05) */
    float learn_rate_motion;    /* slower update under a blob, so a slow animal is not absorbed (default 0.005) */
    int cooldown_frames;        /* after a trigger, wait this long before the next (default 25) */
} mc_config_t;

typedef enum {
    MC_IDLE = 0,          /* nothing interesting */
    MC_CANDIDATE,         /* a blob, not yet confirmed */
    MC_TRIGGER,           /* capture now (reported for one frame) */
    MC_COOLDOWN,          /* recently triggered */
    MC_LIGHTING,          /* global change, background reset */
} mc_state_t;

typedef struct {
    mc_state_t state;
    int blob_area;                  /* pixels of the largest blob */
    int bx0, by0, bx1, by1;         /* its bounding box, inclusive */
    float cx, cy;                   /* its centroid */
    float changed_frac;             /* fraction of the grid that changed */
    float mean_luma;
    int brightness_shift;           /* median difference that was removed */
} mc_result_t;

typedef struct {
    mc_config_t cfg;
    int w, h;
    bool have_bg;
    float bg[MC_MAX_W * MC_MAX_H];
    uint8_t mask[MC_MAX_W * MC_MAX_H];
    uint16_t label[MC_MAX_W * MC_MAX_H];
    int16_t stack[MC_MAX_W * MC_MAX_H * 2];
    bool seen[MC_HISTORY];
    float hist_cx[MC_HISTORY], hist_cy[MC_HISTORY];
    int hist_pos;
    int cooldown;
    uint32_t frames;
} mc_detector_t;

void mc_default_config(mc_config_t *cfg);
/* Grid size up to MC_MAX_W x MC_MAX_H. Returns false if too big. */
bool mc_init(mc_detector_t *d, int w, int h, const mc_config_t *cfg);
/* Processes one luma grid (w*h bytes, row-major) and fills `out`. */
void mc_process(mc_detector_t *d, const uint8_t *luma, mc_result_t *out);
const char *mc_state_name(mc_state_t s);
size_t mc_detector_size(void);

/* Helper for the firmware: box-average an RGB565 frame into a luma grid. */
void mc_rgb565_to_grid(const uint16_t *rgb, int width, int height, int stride_px, uint8_t *grid, int gw, int gh);

#ifdef __cplusplus
}
#endif
