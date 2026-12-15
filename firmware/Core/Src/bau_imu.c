/**
 * @file    bau_imu.c
 * @brief   Portable MPU-6050 IMU calibration and complementary filter.
 */
#include "bau_imu.h"
#include <math.h>
#include <string.h>

void bau_imu_init(bau_imu_t *imu)
{
    if (!imu) {
        return;
    }
    memset(imu, 0, sizeof(*imu));
}

void bau_imu_accel_to_tilt(int16_t ax, int16_t ay, int16_t az,
                           float *roll_deg, float *pitch_deg)
{
    float axg = (float)ax / BAU_IMU_ACCEL_LSB_PER_G;
    float ayg = (float)ay / BAU_IMU_ACCEL_LSB_PER_G;
    float azg = (float)az / BAU_IMU_ACCEL_LSB_PER_G;
    if (roll_deg) {
        *roll_deg = atan2f(ayg, azg) * BAU_IMU_RAD_TO_DEG;
    }
    if (pitch_deg) {
        *pitch_deg = atan2f(-axg, sqrtf(ayg * ayg + azg * azg)) * BAU_IMU_RAD_TO_DEG;
    }
}

void bau_imu_calib_begin(bau_imu_t *imu, uint16_t target_samples)
{
    if (!imu || target_samples == 0u) {
        return;
    }
    imu->calibrating  = true;
    imu->calibrated   = false;
    imu->valid        = false;
    imu->calib_target = target_samples;
    imu->calib_count  = 0u;
    imu->roll_sum     = 0.0;
    imu->pitch_sum    = 0.0;
    imu->gx_sum       = 0.0;
    imu->gy_sum       = 0.0;
    imu->gz_sum       = 0.0;
}

bool bau_imu_calib_feed(bau_imu_t *imu,
                        int16_t ax, int16_t ay, int16_t az,
                        int16_t gx, int16_t gy, int16_t gz)
{
    if (!imu) {
        return false;
    }
    if (!imu->calibrating) {
        return imu->calibrated;
    }

    float r = 0.0f;
    float p = 0.0f;
    bau_imu_accel_to_tilt(ax, ay, az, &r, &p);

    imu->roll_sum  += (double)r;
    imu->pitch_sum += (double)p;
    imu->gx_sum    += (double)gx;
    imu->gy_sum    += (double)gy;
    imu->gz_sum    += (double)gz;
    imu->calib_count++;

    if (imu->calib_count >= imu->calib_target) {
        double n = (double)imu->calib_count;
        imu->roll_offset  = (float)(imu->roll_sum / n);
        imu->pitch_offset = (float)(imu->pitch_sum / n);
        imu->gx_bias      = (float)((imu->gx_sum / n) / (double)BAU_IMU_GYRO_LSB_PER_DPS);
        imu->gy_bias      = (float)((imu->gy_sum / n) / (double)BAU_IMU_GYRO_LSB_PER_DPS);
        imu->gz_bias      = (float)((imu->gz_sum / n) / (double)BAU_IMU_GYRO_LSB_PER_DPS);

        imu->roll_deg     = 0.0f;
        imu->pitch_deg    = 0.0f;
        imu->yaw_deg      = 0.0f;
        imu->gyro_mag_dps = 0.0f;
        imu->calibrating  = false;
        imu->calibrated   = true;
        imu->valid        = true;
        return true;
    }
    return false;
}

void bau_imu_update(bau_imu_t *imu,
                    int16_t ax, int16_t ay, int16_t az,
                    int16_t gx, int16_t gy, int16_t gz,
                    float dt_s)
{
    if (!imu || !(dt_s > 0.0f)) {
        return;
    }

    float accel_roll = 0.0f;
    float accel_pitch = 0.0f;
    bau_imu_accel_to_tilt(ax, ay, az, &accel_roll, &accel_pitch);
    accel_roll  -= imu->roll_offset;
    accel_pitch -= imu->pitch_offset;

    float gyro_roll_rate  = ((float)gx / BAU_IMU_GYRO_LSB_PER_DPS) - imu->gx_bias;
    float gyro_pitch_rate = ((float)gy / BAU_IMU_GYRO_LSB_PER_DPS) - imu->gy_bias;
    float gyro_yaw_rate   = ((float)gz / BAU_IMU_GYRO_LSB_PER_DPS) - imu->gz_bias;

    imu->roll_deg  = BAU_IMU_COMP_ALPHA * (imu->roll_deg  + gyro_roll_rate  * dt_s)
                   + (1.0f - BAU_IMU_COMP_ALPHA) * accel_roll;
    imu->pitch_deg = BAU_IMU_COMP_ALPHA * (imu->pitch_deg + gyro_pitch_rate * dt_s)
                   + (1.0f - BAU_IMU_COMP_ALPHA) * accel_pitch;

    if (fabsf(gyro_yaw_rate) > BAU_IMU_YAW_DEADBAND_DPS) {
        imu->yaw_deg += gyro_yaw_rate * dt_s;
    }

    imu->gyro_mag_dps = sqrtf(gyro_roll_rate  * gyro_roll_rate
                            + gyro_pitch_rate * gyro_pitch_rate
                            + gyro_yaw_rate   * gyro_yaw_rate);
    imu->valid = true;
}

void bau_imu_invalidate(bau_imu_t *imu)
{
    if (!imu) {
        return;
    }
    imu->valid = false;
}
