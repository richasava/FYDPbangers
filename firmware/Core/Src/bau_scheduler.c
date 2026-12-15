/**
 * @file    bau_scheduler.c
 * @brief   1 kHz master tick multi-rate BAU scheduler.
 */
#include "bau_scheduler.h"
#include <string.h>

void bau_scheduler_init(bau_scheduler_t *sched, const bau_io_ops_t *io)
{
    if (!sched) {
        return;
    }
    memset(sched, 0, sizeof(*sched));
    bau_imu_init(&sched->imu);
    bau_ppg_init(&sched->ppg);
    bau_gsr_init(&sched->gsr);
    bau_haptics_init(&sched->haptics);
    if (io) {
        sched->io = *io;
    }
}

void bau_scheduler_tick_1ms(bau_scheduler_t *sched)
{
    if (!sched) {
        return;
    }

    uint32_t t = sched->tick_ms;

    /* 1. Inbound haptic commands (1 kHz poll) */
    if (sched->io.poll_haptic) {
        uint32_t event_id = 0u, intensity = 0u, duration_ms = 0u;
        while (sched->io.poll_haptic(sched->io.ctx, &event_id, &intensity, &duration_ms)) {
            bau_haptics_trigger(&sched->haptics, event_id, intensity, duration_ms);
        }
    }

    /* 2. Haptic PWM update (1 kHz) */
    uint8_t pwm = bau_haptics_tick_1ms(&sched->haptics);
    if (sched->io.set_haptic_pwm) {
        sched->io.set_haptic_pwm(sched->io.ctx, pwm);
    }

    /* 3. PPG acquisition (25 Hz -> every 40 ms) */
    if ((t % BAU_SCHED_PPG_PERIOD_MS) == 0u && sched->io.read_ppg) {
        float raw_ppg = 0.0f;
        if (sched->io.read_ppg(sched->io.ctx, &raw_ppg)) {
            bau_ppg_update(&sched->ppg, raw_ppg);
            sched->ppg_samples++;
        } else {
            bau_ppg_invalidate(&sched->ppg);
        }
    }

    /* 4. GSR acquisition (10 Hz -> every 100 ms) */
    if ((t % BAU_SCHED_GSR_PERIOD_MS) == 0u && sched->io.read_gsr) {
        float gsr_us = 0.0f;
        if (sched->io.read_gsr(sched->io.ctx, &gsr_us)) {
            bau_gsr_update(&sched->gsr, gsr_us);
            sched->gsr_samples++;
        } else {
            sched->gsr.valid = false;
        }
    }

    /* 5. IMU acquisition & WCL frame transmit (100 Hz -> every 10 ms) */
    if ((t % BAU_SCHED_IMU_PERIOD_MS) == 0u) {
        if (sched->io.read_imu) {
            int16_t ax = 0, ay = 0, az = 0, gx = 0, gy = 0, gz = 0;
            if (sched->io.read_imu(sched->io.ctx, &ax, &ay, &az, &gx, &gy, &gz)) {
                if (sched->imu.calibrating) {
                    bau_imu_calib_feed(&sched->imu, ax, ay, az, gx, gy, gz);
                } else {
                    bau_imu_update(&sched->imu, ax, ay, az, gx, gy, gz,
                                   (float)BAU_SCHED_IMU_PERIOD_MS / 1000.0f);
                }
                sched->imu_samples++;
            } else {
                bau_imu_invalidate(&sched->imu);
            }
        }

        if (sched->io.send_frame) {
            bool ok = sched->io.send_frame(
                sched->io.ctx,
                sched->imu.roll_deg, sched->imu.pitch_deg, sched->imu.yaw_deg, sched->imu.valid,
                sched->ppg.hr_bpm, sched->ppg.hr_valid,
                sched->gsr.normalized, sched->gsr.valid);
            if (ok) {
                sched->frames_sent++;
            } else {
                sched->frames_failed++;
            }
        }
    }

    sched->tick_ms++;
}
