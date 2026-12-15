#pragma once

#include <cstdint>

namespace alive {

/** Pure C++ biometric frame matching alive.proto's BiometricFrame. */
struct BiometricSample {
    std::uint32_t seq             = 0;
    std::uint32_t timestamp_ms    = 0;
    float         imu_roll        = 0.0f;
    float         imu_pitch       = 0.0f;
    float         imu_yaw         = 0.0f;
    float         hr_bpm          = 0.0f;
    float         gsr_conductance = 0.0f;
    bool          imu_valid       = false;
    bool          hr_valid        = false;
    bool          gsr_valid       = false;
};

struct ChannelBaseline {
    double        mean    = 0.0;
    double        m2      = 0.0;
    double        stddev  = 0.0;
    std::uint32_t count   = 0;
    bool          valid   = false;
};

struct ZScoreOutput {
    bool  calibrated      = false;
    bool  degraded        = false;  /* true if one or more channels invalid on this sample */
    float z_hr            = 0.0f;
    float z_gsr           = 0.0f;
    float z_motion        = 0.0f;
    float z_composite     = 0.0f;
    float motion_activity = 0.0f;   /* filtered angular speed magnitude (deg/s) */
};

struct CalibrationConfig {
    std::uint32_t target_duration_ms = 45000;  /* 45 s baseline window (<= 60 s N6) */
    std::uint32_t max_duration_ms    = 60000;  /* hard N6 ceiling */
    float         weight_hr          = 0.5f;
    float         weight_gsr         = 0.3f;
    float         weight_motion      = 0.2f;
    float         min_std_hr         = 2.0f;   /* bpm floor to prevent div-by-zero */
    float         min_std_gsr        = 0.05f;  /* normalized conductance floor */
    float         min_std_motion     = 5.0f;   /* deg/s floor */
    float         motion_ema_alpha   = 0.2f;   /* smoothing on angular speed */
};

/**
 * 45 s baseline calibration (N6 <= 60 s) + per-channel Z-score computation:
 *   Zcomposite = 0.5 * Z_HR + 0.3 * Z_GSR + 0.2 * Z_Motion
 */
class BiometricCalibrator {
public:
    explicit BiometricCalibrator(const CalibrationConfig& cfg = CalibrationConfig{});

    void Reset();

    /** Ingest one biometric frame with host/virtual receipt time @p now_ms. */
    ZScoreOutput Ingest(const BiometricSample& sample, std::uint32_t now_ms);

    bool IsCalibrated() const noexcept { return calibrated_; }
    std::uint32_t CalibrationElapsedMs() const noexcept { return calib_elapsed_ms_; }

    const ChannelBaseline& HrBaseline() const noexcept { return hr_base_; }
    const ChannelBaseline& GsrBaseline() const noexcept { return gsr_base_; }
    const ChannelBaseline& MotionBaseline() const noexcept { return motion_base_; }

private:
    static void WelfordPush(ChannelBaseline& b, double x);
    static void FinalizeBaseline(ChannelBaseline& b, float min_std, double fallback_mean);
    float ComputeMotionActivity(const BiometricSample& s, std::uint32_t now_ms);

    CalibrationConfig cfg_{};

    bool          started_          = false;
    bool          calibrated_       = false;
    std::uint32_t start_ms_         = 0;
    std::uint32_t calib_elapsed_ms_ = 0;

    bool          has_prev_imu_     = false;
    std::uint32_t prev_imu_ms_      = 0;
    float         prev_roll_        = 0.0f;
    float         prev_pitch_       = 0.0f;
    float         prev_yaw_         = 0.0f;
    float         motion_ema_       = 0.0f;

    ChannelBaseline hr_base_{};
    ChannelBaseline gsr_base_{};
    ChannelBaseline motion_base_{};
    ZScoreOutput    last_output_{};
};

} // namespace alive
