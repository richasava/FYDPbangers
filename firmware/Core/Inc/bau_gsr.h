/**
 * @file    bau_gsr.h
 * @brief   Portable (HAL-free) 10 Hz Galvanic Skin Response (GSR) filter & normalizer.
 *
 * Implements moving-average smoothing (F8) and baseline normalization (F2)
 * with open-circuit / saturation lead-off detection.
 */
#ifndef BAU_GSR_H
#define BAU_GSR_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BAU_GSR_FS_HZ            10.0f
#define BAU_GSR_MA_WINDOW        8u       /* 0.8 s moving average @ 10 Hz */
#define BAU_GSR_MIN_CONDUCTANCE  0.05f    /* uS floor; below indicates lead-off */
#define BAU_GSR_MAX_CONDUCTANCE  100.0f   /* uS ceiling; above indicates rail fault */

typedef struct {
    float    window[BAU_GSR_MA_WINDOW];
    uint8_t  head;
    uint8_t  count;
    float    running_sum;

    float    baseline_us;
    bool     calibrated;
    bool     calibrating;
    uint16_t calib_target;
    uint16_t calib_count;
    double   calib_sum;

    float    filtered_us;
    float    normalized;   /* 0.5 at rest, 1.0 at >= twice baseline (F2) */
    bool     valid;
} bau_gsr_t;

void bau_gsr_init(bau_gsr_t *gsr);

/** Start baseline calibration over @p target_samples valid 10 Hz readings. */
void bau_gsr_calib_begin(bau_gsr_t *gsr, uint16_t target_samples);

/** Set an explicit baseline conductance (uS) directly. */
bool bau_gsr_set_baseline(bau_gsr_t *gsr, float baseline_us);

/**
 * @brief Ingest one raw GSR conductance reading (microsiemens) at 10 Hz.
 * @return true if @p gsr->valid is true (in-range and calibrated).
 */
bool bau_gsr_update(bau_gsr_t *gsr, float conductance_us);

#ifdef __cplusplus
}
#endif

#endif /* BAU_GSR_H */
