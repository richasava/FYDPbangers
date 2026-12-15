/**
 * @file    bau_imu.h
 * @brief   Portable (HAL-free) MPU-6050 IMU calibration and sensor fusion.
 *
 * Implements gravity-referenced roll/pitch (+/-5 deg, F3), bias-corrected
 * short-term-relative yaw with zero-rate deadband, and complementary filtering
 * (F4, F8). Extracted from main.c so STM32 firmware and host tests compile the
 * exact same C implementation.
 */
#ifndef BAU_IMU_H
#define BAU_IMU_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BAU_IMU_ACCEL_LSB_PER_G    16384.0f  /* AFS_SEL=0 -> +/-2g */
#define BAU_IMU_GYRO_LSB_PER_DPS   131.0f    /* FS_SEL=0  -> +/-250 deg/s */
#define BAU_IMU_COMP_ALPHA         0.95f     /* Complementary filter gyro weight (matches main.c) */
#define BAU_IMU_YAW_DEADBAND_DPS   1.5f      /* Ignore stationary gyro noise */
#define BAU_IMU_RAD_TO_DEG         57.2957795f

typedef struct {
    /* Calibrated rest offsets & gyro biases */
    float roll_offset;
    float pitch_offset;
    float gx_bias;
    float gy_bias;
    float gz_bias;

    /* Fused orientation state (degrees) */
    float roll_deg;
    float pitch_deg;
    float yaw_deg;

    /* Latest angular rate magnitude (deg/s) for motion-activity tracking */
    float gyro_mag_dps;

    /* Calibration accumulator state */
    bool     calibrating;
    bool     calibrated;
    bool     valid;
    uint16_t calib_target;
    uint16_t calib_count;
    double   roll_sum;
    double   pitch_sum;
    double   gx_sum;
    double   gy_sum;
    double   gz_sum;
} bau_imu_t;

void bau_imu_init(bau_imu_t *imu);

/** Compute gravity-referenced roll/pitch (degrees) from raw MPU-6050 accel. */
void bau_imu_accel_to_tilt(int16_t ax, int16_t ay, int16_t az,
                           float *roll_deg, float *pitch_deg);

/** Start non-blocking rest calibration over @p target_samples readings. */
void bau_imu_calib_begin(bau_imu_t *imu, uint16_t target_samples);

/**
 * @brief Feed one raw sample during calibration.
 * @return true once calibration completes on this sample (or already complete).
 */
bool bau_imu_calib_feed(bau_imu_t *imu,
                        int16_t ax, int16_t ay, int16_t az,
                        int16_t gx, int16_t gy, int16_t gz);

/**
 * @brief Update complementary filter (roll/pitch) and deadbanded yaw.
 * @param dt_s Elapsed time in seconds (> 0).
 */
void bau_imu_update(bau_imu_t *imu,
                    int16_t ax, int16_t ay, int16_t az,
                    int16_t gx, int16_t gy, int16_t gz,
                    float dt_s);

/** Mark motion channel invalid (e.g., on I2C read fault). */
void bau_imu_invalidate(bau_imu_t *imu);

#ifdef __cplusplus
}
#endif

#endif /* BAU_IMU_H */
