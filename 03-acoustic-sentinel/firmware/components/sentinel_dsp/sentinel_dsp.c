#include "sentinel_dsp.h"
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define EPS 1e-12f
#define HOP_S ((float)SD_HOP / (float)SD_SAMPLE_RATE)
#define LAG_MIN (SD_SAMPLE_RATE / 1600)   /* 10 samples */
#define LAG_MAX (SD_SAMPLE_RATE / 160)    /* 100 samples */
#define VOICED_THRESHOLD 0.6f
#define QUIET_FRAMES_TO_END 4

void sd_default_config(sd_config_t *c)
{
    c->on_db = 12.0f;
    c->off_db = 6.0f;
    c->min_dbfs = -62.0f;
    c->max_event_s = 3.0f;
    c->scream_min_s = 0.30f;
    c->scream_min_voiced = 0.50f;
    c->scream_min_f0 = 350.0f;
    c->scream_min_rel_db = 20.0f;
    c->impulse_max_attack_s = 0.035f;
    c->glass_min_hf = 0.35f;
    c->glass_min_rel_db = 18.0f;
    c->bang_max_hf = 0.35f;
    c->bang_min_rel_db = 20.0f;
    c->bang_max_s = 0.8f;
    c->scream_max_tonality = 0.75f;
}

void sd_init(sd_detector_t *d, const sd_config_t *cfg)
{
    memset(d, 0, sizeof(*d));
    if (cfg) {
        d->cfg = *cfg;
    } else {
        sd_default_config(&d->cfg);
    }
    for (int i = 0; i < SD_FRAME; i++) {
        d->window[i] = 0.5f - 0.5f * cosf(2.0f * (float)M_PI * (float)i / (float)SD_FRAME);
    }
}

void sd_fft(float *re, float *im, int n)
{
    /* bit reversal */
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) {
            float t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        float ang = -2.0f * (float)M_PI / (float)len;
        float wr = cosf(ang), wi = sinf(ang);
        for (int i = 0; i < n; i += len) {
            float cr = 1.0f, ci = 0.0f;
            for (int k = 0; k < len / 2; k++) {
                int a = i + k, b = i + k + len / 2;
                float tr = re[b] * cr - im[b] * ci;
                float ti = re[b] * ci + im[b] * cr;
                re[b] = re[a] - tr;
                im[b] = im[a] - ti;
                re[a] += tr;
                im[a] += ti;
                float ncr = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = ncr;
            }
        }
    }
}

static int band_edge_bin(int b)
{
    /* 16 log-spaced bands from 100 Hz to 8 kHz */
    float f = 100.0f * powf(80.0f, (float)b / (float)SD_BANDS);
    int k = (int)(f * SD_FRAME / SD_SAMPLE_RATE + 0.5f);
    return k < 1 ? 1 : (k > SD_BINS - 1 ? SD_BINS - 1 : k);
}

void sd_analyse_frame(sd_detector_t *d, const float *x, sd_frame_features_t *f)
{
    float *re = d->fft_re, *im = d->fft_im;
    double sum_sq = 0.0;
    for (int i = 0; i < SD_FRAME; i++) {
        sum_sq += (double)x[i] * x[i];
        re[i] = x[i] * d->window[i];
        im[i] = 0.0f;
    }
    f->energy_db = 10.0f * log10f((float)(sum_sq / SD_FRAME) + EPS);

    sd_fft(re, im, SD_FRAME);
    double p_total = 0, p_hf = 0, p_cent = 0, log_sum = 0, flux = 0, mag_sum = 0;
    int n_flat = 0;
    const int hf_bin = 3000 * SD_FRAME / SD_SAMPLE_RATE;
    for (int k = 1; k < SD_BINS; k++) {
        float p = re[k] * re[k] + im[k] * im[k];
        float mag = sqrtf(p);
        float fk = (float)k * SD_SAMPLE_RATE / SD_FRAME;
        p_total += p;
        p_cent += p * fk;
        if (k >= hf_bin) {
            p_hf += p;
        }
        if (k >= 4 && k < SD_BINS - 1) {
            log_sum += log(p + 1e-20);
            n_flat++;
        }
        float diff = mag - d->prev_mag[k];
        if (diff > 0) {
            flux += diff;
        }
        mag_sum += mag;
        d->prev_mag[k] = mag;
        re[k] = p;   /* keep the power for the bands below */
    }
    f->centroid_hz = (float)(p_cent / (p_total + EPS));
    f->hf_ratio = (float)(p_hf / (p_total + EPS));
    double mean_p = 0;
    for (int k = 4; k < SD_BINS - 1; k++) {
        mean_p += re[k];
    }
    mean_p /= n_flat;
    f->flatness = (float)(exp(log_sum / n_flat) / (mean_p + 1e-20));
    f->flux = (float)(flux / (mag_sum + EPS));

    {
        /* tonality: a Hann-windowed pure tone spreads over ~3 bins, so sum the peak and its neighbours */
        int kmax = 1;
        for (int k = 2; k < SD_BINS; k++) {
            if (re[k] > re[kmax]) {
                kmax = k;
            }
        }
        double peak = re[kmax] + (kmax > 1 ? re[kmax - 1] : 0) + (kmax < SD_BINS - 1 ? re[kmax + 1] : 0);
        f->tonality = (float)(peak / (p_total + EPS));
    }

    for (int b = 0; b < SD_BANDS; b++) {
        int k0 = band_edge_bin(b), k1 = band_edge_bin(b + 1);
        if (k1 <= k0) {
            k1 = k0 + 1;
        }
        double s = 0;
        for (int k = k0; k < k1; k++) {
            s += re[k];
        }
        f->bands_db[b] = 10.0f * log10f((float)(s / (SD_FRAME * SD_FRAME / 4.0)) + EPS);
    }

    /* Periodicity: normalised autocorrelation of the (unwindowed) frame */
    /* Only a real local maximum counts: a low-pass signal is trivially similar to itself
     * at short lags, which would otherwise look 'periodic' at the edge of the lag range. */
    float nr[LAG_MAX + 2];
    for (int lag = LAG_MIN - 1; lag <= LAG_MAX + 1; lag++) {
        double r = 0, e1 = 0, e2 = 0;
        for (int i = 0; i + lag < SD_FRAME; i++) {
            r += (double)x[i] * x[i + lag];
            e1 += (double)x[i] * x[i];
            e2 += (double)x[i + lag] * x[i + lag];
        }
        nr[lag] = (float)(r / sqrt(e1 * e2 + 1e-24));
    }
    float best = 0.0f;
    int best_lag = 0;
    for (int lag = LAG_MIN; lag <= LAG_MAX; lag++) {
        if (nr[lag] > nr[lag - 1] && nr[lag] >= nr[lag + 1] && nr[lag] > best) {
            best = nr[lag];
            best_lag = lag;
        }
    }
    f->periodicity = best < 0 ? 0 : (best > 1 ? 1 : best);
    f->f0_hz = best_lag ? (float)SD_SAMPLE_RATE / (float)best_lag : 0.0f;
}

static sd_label_t classify(const sd_config_t *c, const sd_event_t *e)
{
    /* Impulsive sounds first: breaking glass rings at high, inharmonic frequencies that can
     * look 'voiced' frame by frame, so the sharp onset and the HF energy decide. */
    bool impulsive = e->attack_s <= c->impulse_max_attack_s;
    if (impulsive && e->hf_ratio >= c->glass_min_hf && e->peak_rel_db >= c->glass_min_rel_db) {
        return SD_LABEL_GLASS;
    }
    if (impulsive && e->hf_ratio < c->bang_max_hf && e->peak_rel_db >= c->bang_min_rel_db &&
            e->duration_s <= c->bang_max_s && e->voiced_frac < 0.5f) {
        return SD_LABEL_BANG;
    }
    if (e->duration_s >= c->scream_min_s && e->voiced_frac >= c->scream_min_voiced &&
            e->mean_f0_hz >= c->scream_min_f0 && e->peak_rel_db >= c->scream_min_rel_db &&
            e->tonality <= c->scream_max_tonality) {
        return SD_LABEL_SCREAM;
    }
    return SD_LABEL_OTHER;
}

static void finish_event(sd_detector_t *d, sd_event_cb cb, void *ctx, int *count)
{
    sd_event_t e = {0};
    e.start_frame = d->ev_start;
    e.duration_s = (float)d->ev_frames * HOP_S;
    e.peak_dbfs = d->ev_peak_db;
    e.peak_rel_db = d->ev_peak_db - d->ev_floor_db;
    e.attack_s = (float)(d->ev_peak_frame - d->ev_start) * HOP_S;
    e.voiced_frac = d->ev_frames ? (float)d->ev_voiced / (float)d->ev_frames : 0;
    e.mean_f0_hz = d->ev_voiced ? (float)(d->ev_sum_f0 / d->ev_voiced) : 0;
    e.mean_centroid_hz = d->ev_frames ? (float)(d->ev_sum_centroid / d->ev_frames) : 0;
    e.mean_flatness = d->ev_frames ? (float)(d->ev_sum_flatness / d->ev_frames) : 0;
    e.hf_ratio = d->ev_sum_w > 0 ? (float)(d->ev_sum_hf_w / d->ev_sum_w) : 0;
    e.tonality = d->ev_frames ? (float)(d->ev_sum_tonality / d->ev_frames) : 0;
    e.label = classify(&d->cfg, &e);
    d->in_event = false;
    if (cb) {
        cb(&e, ctx);
    }
    (*count)++;
}

static void step(sd_detector_t *d, sd_event_cb on_event, sd_frame_cb on_frame, void *ctx, int *count)
{
    sd_frame_features_t *f = &d->last;
    sd_analyse_frame(d, d->frame, f);
    float e = f->energy_db;
    if (!d->floor_init) {
        d->floor_db = e;
        d->floor_init = true;
    }
    if (on_frame) {
        on_frame(f, d->floor_db, ctx);
    }

    if (!d->in_event) {
        if (e > d->floor_db + d->cfg.on_db && e > d->cfg.min_dbfs) {
            d->in_event = true;
            d->ev_start = d->frame_index;
            d->ev_frames = d->ev_voiced = d->ev_quiet_frames = 0;
            d->ev_peak_db = -200.0f;
            d->ev_floor_db = d->floor_db;
            d->ev_sum_f0 = d->ev_sum_centroid = d->ev_sum_flatness = d->ev_sum_hf_w = d->ev_sum_w = 0;
            d->ev_sum_tonality = 0;
        } else {
            /* Floor follows quiet sound: falls at once, rises slowly (about 2 dB/s) */
            if (e < d->floor_db) {
                d->floor_db = e;
            } else {
                d->floor_db += 0.03f;
            }
        }
    }
    if (d->in_event) {
        d->ev_frames++;
        if (e > d->ev_peak_db) {
            d->ev_peak_db = e;
            d->ev_peak_frame = d->frame_index;
        }
        bool loud_enough = e > d->ev_floor_db + d->cfg.off_db;
        if (loud_enough && f->periodicity >= VOICED_THRESHOLD) {
            d->ev_voiced++;
            d->ev_sum_f0 += f->f0_hz;
        }
        d->ev_sum_centroid += f->centroid_hz;
        d->ev_sum_flatness += f->flatness;
        d->ev_sum_tonality += f->tonality;
        double w = pow(10.0, e / 10.0);
        d->ev_sum_hf_w += w * f->hf_ratio;
        d->ev_sum_w += w;
        d->ev_quiet_frames = loud_enough ? 0 : d->ev_quiet_frames + 1;
        bool too_long = (float)d->ev_frames * HOP_S >= d->cfg.max_event_s;
        if (d->ev_quiet_frames >= QUIET_FRAMES_TO_END || too_long) {
            /* quiet tail frames are not part of the event */
            d->ev_frames -= d->ev_quiet_frames;
            finish_event(d, on_event, ctx, count);
            if (too_long) {
                /* A sound that just keeps going (fan, rain, traffic) is the new background */
                float bg = e - d->cfg.off_db;
                d->floor_db = bg > d->floor_db ? bg : d->floor_db;
            }
        }
    }
    d->frame_index++;
}

int sd_process(sd_detector_t *d, const int16_t *x, size_t n, sd_event_cb on_event, sd_frame_cb on_frame, void *ctx)
{
    int count = 0;
    for (size_t i = 0; i < n; i++) {
        d->frame[d->fill++] = (float)x[i] * (1.0f / 32768.0f);
        if (d->fill == SD_FRAME) {
            step(d, on_event, on_frame, ctx, &count);
            memmove(d->frame, d->frame + SD_HOP, (SD_FRAME - SD_HOP) * sizeof(float));
            d->fill = SD_FRAME - SD_HOP;
        }
    }
    return count;
}

size_t sd_detector_size(void)
{
    return sizeof(sd_detector_t);
}

float sd_noise_floor_db(const sd_detector_t *d)
{
    return d->floor_db;
}

const char *sd_label_name(sd_label_t l)
{
    static const char *names[SD_LABEL_COUNT] = { "none", "other", "scream", "glass_break", "bang" };
    return (l >= 0 && l < SD_LABEL_COUNT) ? names[l] : "?";
}

int sd_label_severity(sd_label_t l)
{
    switch (l) {
    case SD_LABEL_SCREAM:
    case SD_LABEL_GLASS:
        return 3;
    case SD_LABEL_BANG:
        return 2;
    case SD_LABEL_OTHER:
        return 1;
    default:
        return 0;
    }
}
