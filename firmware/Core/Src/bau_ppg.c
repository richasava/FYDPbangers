/**
 * @file    bau_ppg.c
 * @brief   4th-order Butterworth bandpass (0.5-4.0 Hz @ 25 Hz) + parabolic peak
 *          interpolation + M=4 beat rolling average.
 */
#include "bau_ppg.h"
#include <math.h>
#include <string.h>

/*
 * Exact bilinear-transformed 4th-order Butterworth bandpass SOS coefficients
 * for fs = 25.0 Hz, passband = [0.5, 4.0] Hz (two conjugate pole pairs, max |p| = 0.920):
 *   H(z) = prod_{i=0..1} (b0 + b1 z^-1 + b2 z^-2) / (1 + a1 z^-1 + a2 z^-2)
 *   -3.01 dB at 0.5 Hz & 4.0 Hz; -30.0 dB at 0.1 Hz; -32.0 dB at 10.0 Hz.
 */
typedef struct {
    float b0, b1, b2;
    float a1, a2;
} biquad_coeff_t;

static const biquad_coeff_t k_ppg_sos[2] = {
    { 0.3425653758f, 0.0f, -0.3425653758f, -0.8071314389f, 0.3479734331f },
    { 0.3425653758f, 0.0f, -0.3425653758f, -1.8291984416f, 0.8467213286f },
};

static float biquad_step(bau_biquad_state_t *st, const biquad_coeff_t *c, float x)
{
    /* Transposed Direct Form II */
    float y = c->b0 * x + st->z1;
    st->z1  = c->b1 * x - c->a1 * y + st->z2;
    st->z2  = c->b2 * x - c->a2 * y;
    return y;
}

void bau_ppg_init(bau_ppg_t *ppg)
{
    if (!ppg) {
        return;
    }
    memset(ppg, 0, sizeof(*ppg));
}

float bau_ppg_filter_sample(bau_ppg_t *ppg, float raw_sample)
{
    if (!ppg) {
        return 0.0f;
    }
    float y = biquad_step(&ppg->sos[0], &k_ppg_sos[0], raw_sample);
    y       = biquad_step(&ppg->sos[1], &k_ppg_sos[1], y);
    ppg->last_filtered = y;
    return y;
}

bool bau_ppg_update(bau_ppg_t *ppg, float raw_sample)
{
    if (!ppg) {
        return false;
    }

    uint64_t k = ppg->sample_count;
    if (k == 0u) {
        ppg->dc_anchor = raw_sample;
    }
    float y = bau_ppg_filter_sample(ppg, raw_sample - ppg->dc_anchor);
    ppg->sample_count++;

    /* Track decaying envelope of positive peaks only after filter warmup */
    if (k >= BAU_PPG_WARMUP_SAMPLES) {
        ppg->peak_env *= 0.985f;
        if (y > ppg->peak_env) {
            ppg->peak_env = y;
        }
    }

    /* Check timeout / flatline dropout */
    if (ppg->has_prev_peak && (k - ppg->prev_peak_k) > BAU_PPG_TIMEOUT_SAMPLES) {
        bau_ppg_invalidate(ppg);
    }

    /* Need at least 3 samples and filter warmup before peak detection */
    if (k >= BAU_PPG_WARMUP_SAMPLES) {
        float ym = ppg->y_prev2;
        float y0 = ppg->y_prev1;
        float yp = y;

        /* Adaptive threshold rejects small dicrotic notches and noise floor */
        float thresh = ppg->peak_env * 0.45f;
        if (thresh < BAU_PPG_MIN_AMPLITUDE) {
            thresh = BAU_PPG_MIN_AMPLITUDE;
        }

        if (y0 > ym && y0 >= yp && y0 > thresh) {
            /* Parabolic sub-sample peak offset in [-0.5, 0.5] samples */
            float denom = ym - 2.0f * y0 + yp;
            float delta = 0.0f;
            if (fabsf(denom) > 1.0e-12f) {
                delta = 0.5f * (ym - yp) / denom;
                if (delta < -0.5f) delta = -0.5f;
                if (delta >  0.5f) delta =  0.5f;
            }

            uint64_t peak_k = k - 1u;

            if (!ppg->has_prev_peak) {
                ppg->has_prev_peak   = true;
                ppg->prev_peak_k     = peak_k;
                ppg->prev_peak_delta = delta;
            } else {
                float dt_samples = (float)(peak_k - ppg->prev_peak_k)
                                 + (delta - ppg->prev_peak_delta);
                float ibi_s = dt_samples / BAU_PPG_FS_HZ;

                float min_ibi_s = 60.0f / BAU_PPG_MAX_BPM; /* 0.300 s refractory */
                float max_ibi_s = 60.0f / BAU_PPG_MIN_BPM; /* 1.333 s */

                if (ibi_s >= min_ibi_s && ibi_s <= max_ibi_s) {
                    ppg->ibi_ring[ppg->ibi_head] = ibi_s;
                    ppg->ibi_head = (uint8_t)((ppg->ibi_head + 1u) % BAU_PPG_AVG_BEATS);
                    if (ppg->ibi_count < BAU_PPG_AVG_BEATS) {
                        ppg->ibi_count++;
                    }

                    ppg->prev_peak_k     = peak_k;
                    ppg->prev_peak_delta = delta;

                    if (ppg->ibi_count == BAU_PPG_AVG_BEATS) {
                        float sum = 0.0f;
                        for (uint8_t i = 0u; i < BAU_PPG_AVG_BEATS; i++) {
                            sum += ppg->ibi_ring[i];
                        }
                        float mean_ibi = sum / (float)BAU_PPG_AVG_BEATS;
                        ppg->hr_bpm   = 60.0f / mean_ibi;
                        ppg->hr_valid = true;
                    }
                } else if (ibi_s > max_ibi_s) {
                    /* Missed beat(s): reset rolling average & re-anchor */
                    ppg->prev_peak_k     = peak_k;
                    ppg->prev_peak_delta = delta;
                    ppg->ibi_count       = 0u;
                    ppg->ibi_head        = 0u;
                    ppg->hr_valid        = false;
                }
                /* If ibi_s < min_ibi_s (refractory), ignore spurious secondary peak */
            }
        }
    }

    ppg->y_prev2 = ppg->y_prev1;
    ppg->y_prev1 = y;
    return ppg->hr_valid;
}

void bau_ppg_invalidate(bau_ppg_t *ppg)
{
    if (!ppg) {
        return;
    }
    ppg->hr_valid      = false;
    ppg->hr_bpm        = 0.0f;
    ppg->has_prev_peak = false;
    ppg->ibi_count     = 0u;
    ppg->ibi_head      = 0u;
    ppg->peak_env      = 0.0f;
}
