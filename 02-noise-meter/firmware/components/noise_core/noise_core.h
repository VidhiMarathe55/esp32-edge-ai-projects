/*
 * Sound level meter core: A-weighting filter, levels and a quiet/busy/loud
 * decision with hysteresis. Plain C99, no ESP-IDF dependency, so the exact same
 * code is unit-tested on a PC (see host/tests).
 *
 * Levels follow the usual sound-level-meter terms:
 *   LAeq,125ms  A-weighted energy average over each 125 ms block
 *   LAeq,1s     energy average of the last 8 blocks (what the display shows)
 *   LAeq,T      energy average over a logging interval T (e.g. 60 s), plus LAmax,125ms
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NC_SAMPLE_RATE_HZ   48000
#define NC_BLOCK_SAMPLES    (NC_SAMPLE_RATE_HZ / 8)   /* 125 ms */
#define NC_SLOW_BLOCKS      8                         /* 1 s */
#define NC_N_BIQUADS        3
#define NC_FLOOR_DB         (-120.0f)

typedef struct {
    float b0, b1, b2, a1, a2;
} nc_biquad_t;

typedef struct {
    float cal_offset_db;              /* dB SPL = dBFS + cal_offset_db */
    float z1[NC_N_BIQUADS], z2[NC_N_BIQUADS];
    float dc_x1, dc_y1;               /* DC-blocking high-pass state */
    double block_sum;                 /* sum of squares in the current block */
    uint32_t block_n;
    double recent[NC_SLOW_BLOCKS];    /* mean squares of the last blocks */
    uint32_t recent_count, recent_pos;
    double interval_sum;              /* sum of block mean squares in the interval */
    uint32_t interval_blocks;
    double interval_max;
    float last_block_db;
} noise_meter_t;

/* A-weighting coefficients for 48 kHz (from host/design_aweighting.py). */
extern const nc_biquad_t nc_aweighting_48k[NC_N_BIQUADS];

void nm_init(noise_meter_t *m, float cal_offset_db);
/* Feeds 16-bit samples. Returns how many 125 ms blocks were completed. */
int nm_process(noise_meter_t *m, const int16_t *x, size_t n);
/* A-weighted level of the last finished 125 ms block, calibrated (dBA). */
float nm_level_fast(const noise_meter_t *m);
/* A-weighted energy average of the last 1 s, calibrated (dBA). */
float nm_level_1s(const noise_meter_t *m);
/* LAeq and LAmax of the interval since the last call, then starts a new interval. Returns block count. */
uint32_t nm_interval_take(noise_meter_t *m, float *leq_db, float *lmax_db);
/* Helper: mean square of full-scale-normalised signal -> dB. */
float nc_ms_to_db(double mean_square, float cal_offset_db);

/* ---------------- Quiet / busy / loud decision ---------------- */

typedef enum { NA_QUIET = 0, NA_BUSY, NA_LOUD } na_zone_t;

typedef struct {
    float busy_db;       /* zone becomes BUSY at or above this */
    float loud_db;       /* zone becomes LOUD at or above this */
    float hysteresis_db; /* must drop this far below a limit to leave its zone */
    float hold_s;        /* LOUD must last this long before the alarm starts */
    float release_s;     /* not-LOUD must last this long before the alarm stops */
    na_zone_t zone;
    bool alarm;
    float loud_time_s, quiet_time_s;
    float alarm_total_s; /* total alarm time, for logging */
} noise_alert_t;

void na_init(noise_alert_t *a, float busy_db, float loud_db, float hysteresis_db, float hold_s, float release_s);
/* Updates with a new level measured over dt_s seconds; returns the current zone. */
na_zone_t na_update(noise_alert_t *a, float level_db, float dt_s);
const char *na_zone_name(na_zone_t z);

#ifdef __cplusplus
}
#endif
