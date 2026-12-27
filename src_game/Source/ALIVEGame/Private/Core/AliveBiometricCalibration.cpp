#include "Core/AliveBiometricCalibration.h"

#include <algorithm>
#include <cmath>

namespace alive {

BiometricCalibrator::BiometricCalibrator(const CalibrationConfig& cfg) : cfg_(cfg) {}

void BiometricCalibrator::Reset() {
    started_          = false;
    calibrated_       = false;
    start_ms_         = 0;
    calib_elapsed_ms_ = 0;
    has_prev_imu_     = false;
    prev_imu_ms_      = 0;
    prev_roll_        = 0.0f;
    prev_pitch_       = 0.0f;
    prev_yaw_         = 0.0f;
    motion_ema_       = 0.0f;
    hr_base_          = ChannelBaseline{};
    gsr_base_         = ChannelBaseline{};
    motion_base_      = ChannelBaseline{};
    last_output_      = ZScoreOutput{};
}

void BiometricCalibrator::WelfordPush(ChannelBaseline& b, double x) {
    b.count++;
    const double delta  = x - b.mean;
    b.mean             += delta / static_cast<double>(b.count);
    const double delta2 = x - b.mean;
    b.m2               += delta * delta2;
}

void BiometricCalibrator::FinalizeBaseline(ChannelBaseline& b, float min_std, double fallback_mean) {
    if (b.count == 0) {
        b.mean   = fallback_mean;
        b.stddev = static_cast<double>(min_std);
        b.valid  = false;
        return;
    }
    const double var = (b.count > 1) ? (b.m2 / static_cast<double>(b.count - 1)) : 0.0;
    b.stddev         = std::max(std::sqrt(std::max(var, 0.0)), static_cast<double>(min_std));
    b.valid          = true;
}

float BiometricCalibrator::ComputeMotionActivity(const BiometricSample& s, std::uint32_t now_ms) {
    if (!s.imu_valid) {
        return motion_ema_;
    }
    if (!has_prev_imu_) {
        has_prev_imu_ = true;
        prev_imu_ms_  = now_ms;
        prev_roll_    = s.imu_roll;
        prev_pitch_   = s.imu_pitch;
        prev_yaw_     = s.imu_yaw;
        motion_ema_   = 0.0f;
        return 0.0f;
    }

    const std::uint32_t dt_ms = now_ms - prev_imu_ms_;
    if (dt_ms > 0) {
        const float dt_s = static_cast<float>(dt_ms) / 1000.0f;
        const float dr   = (s.imu_roll  - prev_roll_)  / dt_s;
        const float dp   = (s.imu_pitch - prev_pitch_) / dt_s;
        const float dy   = std::remainder(s.imu_yaw - prev_yaw_, 360.f)   / dt_s;
        const float mag  = std::sqrt(dr * dr + dp * dp + dy * dy);
        motion_ema_      = cfg_.motion_ema_alpha * mag + (1.0f - cfg_.motion_ema_alpha) * motion_ema_;
    }

    prev_imu_ms_ = now_ms;
    prev_roll_   = s.imu_roll;
    prev_pitch_  = s.imu_pitch;
    prev_yaw_    = s.imu_yaw;
    return motion_ema_;
}

ZScoreOutput BiometricCalibrator::Ingest(const BiometricSample& sample, std::uint32_t now_ms) {
    if (!started_) {
        started_  = true;
        start_ms_ = now_ms;
    }

    const float motion = ComputeMotionActivity(sample, now_ms);

    if (!calibrated_) {
        calib_elapsed_ms_ = now_ms - start_ms_;

        const bool all_channels_seen = (hr_base_.count > 0 && gsr_base_.count > 0 && motion_base_.count > 0);
        const bool target_reached    = (calib_elapsed_ms_ >= cfg_.target_duration_ms) && all_channels_seen;
        const bool ceiling_reached   = (calib_elapsed_ms_ >= cfg_.max_duration_ms);

        if (target_reached || ceiling_reached) {
            /* Finalize baseline from [0, target_duration_ms) without polluting it with the first post-calib sample */
            FinalizeBaseline(hr_base_,     cfg_.min_std_hr,     70.0);
            FinalizeBaseline(gsr_base_,    cfg_.min_std_gsr,    1.0);
            FinalizeBaseline(motion_base_, cfg_.min_std_motion, 0.0);
            calibrated_ = true;
        } else {
            if (sample.hr_valid && sample.hr_bpm > 0.0f) {
                WelfordPush(hr_base_, static_cast<double>(sample.hr_bpm));
            }
            if (sample.gsr_valid && sample.gsr_conductance >= 0.0f) {
                WelfordPush(gsr_base_, static_cast<double>(sample.gsr_conductance));
            }
            if (sample.imu_valid) {
                WelfordPush(motion_base_, static_cast<double>(motion));
            }
            ZScoreOutput out{};
            out.calibrated      = false;
            out.motion_activity = motion;
            last_output_        = out;
            return out;
        }
    }

    ZScoreOutput out{};
    out.calibrated      = true;
    out.motion_activity = motion;

    float weight_sum   = 0.0f;
    float weighted_sum = 0.0f;
    int   valid_count  = 0;

    if (hr_base_.valid && sample.hr_valid && sample.hr_bpm > 0.0f) {
        out.z_hr      = static_cast<float>((static_cast<double>(sample.hr_bpm) - hr_base_.mean) / hr_base_.stddev);
        weighted_sum += cfg_.weight_hr * out.z_hr;
        weight_sum   += cfg_.weight_hr;
        valid_count++;
    } else {
        out.degraded = true;
    }

    if (gsr_base_.valid && sample.gsr_valid && sample.gsr_conductance >= 0.0f) {
        out.z_gsr     = static_cast<float>((static_cast<double>(sample.gsr_conductance) - gsr_base_.mean) / gsr_base_.stddev);
        weighted_sum += cfg_.weight_gsr * out.z_gsr;
        weight_sum   += cfg_.weight_gsr;
        valid_count++;
    } else {
        out.degraded = true;
    }

    if (motion_base_.valid && sample.imu_valid) {
        out.z_motion  = static_cast<float>((static_cast<double>(motion) - motion_base_.mean) / motion_base_.stddev);
        weighted_sum += cfg_.weight_motion * out.z_motion;
        weight_sum   += cfg_.weight_motion;
        valid_count++;
    } else {
        out.degraded = true;
    }

    if (valid_count > 0 && weight_sum > 0.0f) {
        out.z_composite = weighted_sum / weight_sum;
    } else {
        /* All channels dropped: hold previous composite Z-score safely */
        out.z_composite = last_output_.z_composite;
    }

    last_output_ = out;
    return out;
}

} // namespace alive
