/**
 * @file    bau_gsr.c
 * @brief   10 Hz GSR moving-average filter and baseline normalizer.
 */
#include "bau_gsr.h"
#include <string.h>

void bau_gsr_init(bau_gsr_t *gsr)
{
    if (!gsr) {
        return;
    }
    memset(gsr, 0, sizeof(*gsr));
}

void bau_gsr_calib_begin(bau_gsr_t *gsr, uint16_t target_samples)
{
    if (!gsr || target_samples == 0u) {
        return;
    }
    gsr->count = 0u;
    gsr->head = 0u;
    gsr->calibrating  = true;
    gsr->calibrated   = false;
    gsr->valid        = false;
    gsr->calib_target = target_samples;
    gsr->calib_count  = 0u;
    gsr->calib_sum    = 0.0;
}

bool bau_gsr_set_baseline(bau_gsr_t *gsr, float baseline_us)
{
    if (!gsr || !(baseline_us >= BAU_GSR_MIN_CONDUCTANCE && baseline_us <= BAU_GSR_MAX_CONDUCTANCE)) {
        return false;
    }
    gsr->baseline_us = baseline_us;
    gsr->calibrated  = true;
    gsr->calibrating = false;
    return true;
}

bool bau_gsr_update(bau_gsr_t *gsr, float conductance_us)
{
    if (!gsr) {
        return false;
    }

    if (!(conductance_us >= BAU_GSR_MIN_CONDUCTANCE && conductance_us <= BAU_GSR_MAX_CONDUCTANCE)) {
        gsr->valid      = false;
        gsr->normalized = 0.0f;
        return false;
    }

    /* Update moving average ring and recompute exact sum (eliminates float drift) */
    if (gsr->count < BAU_GSR_MA_WINDOW) {
        gsr->count++;
    }
    gsr->window[gsr->head] = conductance_us;
    gsr->head              = (uint8_t)((gsr->head + 1u) % BAU_GSR_MA_WINDOW);

    float sum = 0.0f;
    for (uint8_t i = 0u; i < gsr->count; i++) {
        sum += gsr->window[i];
    }
    gsr->running_sum = sum;
    gsr->filtered_us = sum / (float)gsr->count;

    if (gsr->calibrating) {
        gsr->calib_sum += (double)gsr->filtered_us;
        gsr->calib_count++;
        if (gsr->calib_count >= gsr->calib_target) {
            gsr->baseline_us = (float)(gsr->calib_sum / (double)gsr->calib_count);
            gsr->calibrating = false;
            gsr->calibrated  = true;
        }
    }

    if (gsr->calibrated && gsr->baseline_us >= BAU_GSR_MIN_CONDUCTANCE) {
        /* F2: preserve responses below rest as well as increases. */
        const float level = 0.5f * gsr->filtered_us / gsr->baseline_us;
        gsr->normalized = level > 1.0f ? 1.0f : level;
        gsr->valid      = true;
        return true;
    }

    gsr->valid      = false;
    gsr->normalized = 0.0f;
    return false;
}
