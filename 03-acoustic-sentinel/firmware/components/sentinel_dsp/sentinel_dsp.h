/*
 * Acoustic event detection for distress sounds: screams, breaking glass, bangs.
 *
 * Plain C99 with no ESP-IDF dependency; the firmware and the PC tests run this
 * same file. It is a transparent rule-based baseline on hand-picked audio
 * features, meant to work on day one and to collect labelled clips for a
 * learned classifier later.
 *
 * Pipeline per 16 ms hop (512-sample Hann frame at 16 kHz):
 *   frame features -> adaptive noise floor -> event segmentation -> segment features -> rules -> label
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SD_SAMPLE_RATE   16000
#define SD_FRAME         512
#define SD_HOP           256
#define SD_BINS          (SD_FRAME / 2 + 1)
#define SD_BANDS         16      /* log-spaced display bands */

typedef enum {
    SD_LABEL_NONE = 0,
    SD_LABEL_OTHER,       /* loud, but not one of the classes below */
    SD_LABEL_SCREAM,
    SD_LABEL_GLASS,
    SD_LABEL_BANG,
    SD_LABEL_COUNT
} sd_label_t;

typedef struct {
    float energy_db;      /* frame RMS in dBFS */
    float centroid_hz;
    float flatness;       /* 0 = tonal, 1 = white noise */
    float hf_ratio;       /* energy above 3 kHz / total */
    float flux;           /* positive spectral flux, relative */
    float periodicity;    /* normalised autocorrelation peak, 0..1 */
    float f0_hz;          /* lag of that peak as a frequency (200..1600 Hz) */
    float tonality;       /* strongest bin / total power: near 1 for a pure whistle */
    float bands_db[SD_BANDS];
} sd_frame_features_t;

typedef struct {
    sd_label_t label;
    float duration_s;
    float peak_rel_db;    /* peak level above the noise floor */
    float peak_dbfs;
    float attack_s;       /* onset to peak */
    float voiced_frac;    /* fraction of frames with strong periodicity */
    float mean_f0_hz;     /* over voiced frames */
    float mean_centroid_hz;
    float mean_flatness;
    float hf_ratio;       /* energy-weighted */
    float tonality;       /* mean over the event */
    uint32_t start_frame;
} sd_event_t;

typedef struct {
    float on_db;          /* start an event this far above the floor (default 12) */
    float off_db;         /* end it when below floor + off_db (default 6) */
    float min_dbfs;       /* ignore anything quieter than this (default -62) */
    float max_event_s;    /* force an end after this long (default 3) */
    /* rule thresholds */
    float scream_min_s, scream_min_voiced, scream_min_f0, scream_min_rel_db;
    float impulse_max_attack_s;
    float glass_min_hf, glass_min_rel_db;
    float bang_max_hf, bang_min_rel_db, bang_max_s;
    float scream_max_tonality;  /* a voice spreads energy over harmonics; a whistle does not */
} sd_config_t;

typedef struct {
    sd_config_t cfg;
    float window[SD_FRAME];
    float frame[SD_FRAME];          /* sliding analysis buffer */
    size_t fill;
    float prev_mag[SD_BINS];
    float fft_re[SD_FRAME], fft_im[SD_FRAME];
    float floor_db;
    bool floor_init;
    uint32_t frame_index;
    /* current event accumulators */
    bool in_event;
    uint32_t ev_start, ev_frames, ev_peak_frame, ev_quiet_frames, ev_voiced;
    float ev_peak_db, ev_floor_db;
    double ev_sum_f0, ev_sum_centroid, ev_sum_flatness, ev_sum_hf_w, ev_sum_w, ev_sum_tonality;
    sd_frame_features_t last;
} sd_detector_t;

void sd_default_config(sd_config_t *cfg);
void sd_init(sd_detector_t *d, const sd_config_t *cfg);
/*
 * Feeds samples. Calls on_event for every finished event (label != NONE) and
 * on_frame for every analysed frame (either callback may be NULL).
 * Returns the number of events finished.
 */
typedef void (*sd_event_cb)(const sd_event_t *ev, void *ctx);
typedef void (*sd_frame_cb)(const sd_frame_features_t *f, float floor_db, void *ctx);
int sd_process(sd_detector_t *d, const int16_t *x, size_t n, sd_event_cb on_event, sd_frame_cb on_frame, void *ctx);
float sd_noise_floor_db(const sd_detector_t *d);
/* sizeof(sd_detector_t), so bindings can treat the state as opaque memory. */
size_t sd_detector_size(void);
const char *sd_label_name(sd_label_t l);
/* Severity used in alerts: 0 none, 1 info, 2 warning, 3 critical */
int sd_label_severity(sd_label_t l);

/* Exposed for tests: frame analysis on SD_FRAME normalised samples. */
void sd_analyse_frame(sd_detector_t *d, const float *frame, sd_frame_features_t *out);
/* In-place radix-2 complex FFT, n a power of two. */
void sd_fft(float *re, float *im, int n);

#ifdef __cplusplus
}
#endif
