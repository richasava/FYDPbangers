/**
 * @file    bau_scheduler.h
 * @brief   Portable 1 kHz master tick scheduler for BAU multi-rate acquisition.
 *
 * Schedule (Design Doc N2):
 *   - 1000 Hz (every   1 ms): haptic PWM update + inbound haptic RX poll
 *   -  100 Hz (every  10 ms): IMU sample + fusion + WCL BiometricFrame transmit
 *   -   25 Hz (every  40 ms): PPG sample + bandpass/peak/HR update
 *   -   10 Hz (every 100 ms): GSR sample + moving-average/norm update
 */
#ifndef BAU_SCHEDULER_H
#define BAU_SCHEDULER_H

#include "bau_gsr.h"
#include "bau_haptics.h"
#include "bau_imu.h"
#include "bau_ppg.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BAU_SCHED_IMU_PERIOD_MS  10u   /* 100 Hz */
#define BAU_SCHED_PPG_PERIOD_MS  40u   /*  25 Hz */
#define BAU_SCHED_GSR_PERIOD_MS  100u  /*  10 Hz */

typedef struct {
    bool (*read_imu)(void *ctx, int16_t *ax, int16_t *ay, int16_t *az,
                     int16_t *gx, int16_t *gy, int16_t *gz);
    bool (*read_ppg)(void *ctx, float *raw_sample);
    bool (*read_gsr)(void *ctx, float *conductance_us);
    void (*set_haptic_pwm)(void *ctx, uint8_t duty_0_255);
    bool (*send_frame)(void *ctx,
                       float roll, float pitch, float yaw, bool imu_valid,
                       float hr_bpm, bool hr_valid,
                       float gsr, bool gsr_valid);
    bool (*poll_haptic)(void *ctx,
                        uint32_t *event_id, uint32_t *intensity, uint32_t *duration_ms);
    void *ctx;
} bau_io_ops_t;

typedef struct {
    bau_imu_t     imu;
    bau_ppg_t     ppg;
    bau_gsr_t     gsr;
    bau_haptics_t haptics;
    bau_io_ops_t  io;

    uint32_t tick_ms;
    uint32_t imu_samples;
    uint32_t ppg_samples;
    uint32_t gsr_samples;
    uint32_t frames_sent;
    uint32_t frames_failed;
} bau_scheduler_t;

void bau_scheduler_init(bau_scheduler_t *sched, const bau_io_ops_t *io);

/** Advance the BAU by exactly 1 ms (1 kHz master tick). */
void bau_scheduler_tick_1ms(bau_scheduler_t *sched);

#ifdef __cplusplus
}
#endif

#endif /* BAU_SCHEDULER_H */
