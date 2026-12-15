/**
 * @file    bau_ppg.h
 * @brief   Portable (HAL-free) 25 Hz PPG heart-rate estimator (MAX30102).
 *
 * Implements the BAU Section 3.1.3-3.1.4 pipeline:
 *   - 4th-order Butterworth band-pass filter (0.5 - 4.0 Hz @ fs = 25 Hz, 2 SOS biquads)
 *   - Local peak detection with refractory period & adaptive amplitude threshold
 *   - Parabolic sub-sample peak interpolation
 *   - M = 4 beat rolling average (meets F1: +/-5 bpm across 50-180 bpm)
 */
#ifndef BAU_PPG_H
#define BAU_PPG_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BAU_PPG_FS_HZ               25.0f
#define BAU_PPG_AVG_BEATS           4u
#define BAU_PPG_MIN_BPM             45.0f
#define BAU_PPG_MAX_BPM             200.0f
#define BAU_PPG_WARMUP_SAMPLES      25u     /* 1.0 s filter settle before arming */
#define BAU_PPG_TIMEOUT_SAMPLES     63u     /* ~2.5 s without beat => signal lost */
#define BAU_PPG_MIN_AMPLITUDE       1.0e-3f /* minimum filtered peak to reject flatline */

typedef struct {
    float z1;
    float z2;
} bau_biquad_state_t;

typedef struct {
    /* 4th-order Butterworth bandpass = 2 cascaded SOS biquads */
    bau_biquad_state_t sos[2];

    /* 3-point sliding window of filtered samples for parabolic peak pick */
    float y_prev2;
    float y_prev1;
    float last_filtered;

    /* Adaptive threshold envelope & turn-on DC pedestal anchor */
    float dc_anchor;
    float peak_env;

    /* Sample counter & last detected peak (integer index + fractional offset) */
    uint64_t sample_count;
    bool     has_prev_peak;
    uint64_t prev_peak_k;
    float    prev_peak_delta;

    /* M=4 beat rolling inter-beat-interval (seconds) ring */
    float   ibi_ring[BAU_PPG_AVG_BEATS];
    uint8_t ibi_head;
    uint8_t ibi_count;

    /* Output */
    float hr_bpm;
    bool  hr_valid;
} bau_ppg_t;

void bau_ppg_init(bau_ppg_t *ppg);

/**
 * @brief Run one sample through the 4th-order Butterworth bandpass filter only.
 *        Exposed for direct filter frequency-response unit testing.
 */
float bau_ppg_filter_sample(bau_ppg_t *ppg, float raw_sample);

/**
 * @brief Ingest one raw PPG sample at 25 Hz and update HR estimate.
 * @return true if @p ppg->hr_valid is true after this sample.
 */
bool bau_ppg_update(bau_ppg_t *ppg, float raw_sample);

/** Reset peak/IBI lock state on sensor read fault without clearing filter history. */
void bau_ppg_invalidate(bau_ppg_t *ppg);

#ifdef __cplusplus
}
#endif

#endif /* BAU_PPG_H */
