#pragma once

#include "AliveBiometricCalibration.h"
#include "AliveEngagementFsm.h"
#include <algorithm>
#include <cmath>

namespace alive {

// Shared by the UE game-thread adapter and the unpaced host test.
struct Controls {
    int roll = 0, pitch = 0, yaw = 0;
    bool heart = false, skin = false, center = false, drop = false;
    bool held = false;
};

struct KeyboardDevice {
    BiometricSample frame{};
    bool armed = false;
    bool biometrics = true;
    std::uint32_t tick = 0;

    void Center() {
        frame.imu_roll = frame.imu_pitch = frame.imu_yaw = 0;
    }

    // Caller advances exactly 10 virtual ms per step. Release holds the angle.
    bool Step(const Controls& keys) {
        frame.seq = tick++;
        frame.timestamp_ms = frame.seq * 10u;
        if (keys.drop) {
            armed = false;
            Center();
        } else if (!keys.held && !keys.roll && !keys.pitch && !keys.yaw && !keys.heart && !keys.skin) {
            armed = true;
        }
        frame.imu_valid = armed;
        frame.hr_valid = frame.gsr_valid = armed && biometrics;
        if (!armed) return false;

        if (keys.center) {
            Center();
        } else {
            const float r = frame.imu_roll + keys.roll * 0.45f;
            const float p = frame.imu_pitch + keys.pitch * 0.45f;
            const float scale = std::max(1.f, std::hypot(r, p) / 25.f);
            frame.imu_roll = r / scale;
            frame.imu_pitch = p / scale;
            frame.imu_yaw = std::remainder(frame.imu_yaw + keys.yaw * 0.6f, 360.f);
        }
        // Use known rest values during the short synthetic baseline.
        if (frame.seq % 4 == 0 || !frame.hr_bpm)
            frame.hr_bpm = frame.seq >= 200 && keys.heart ? 96.f : 72.f;
        if (frame.seq % 10 == 0 || !frame.gsr_conductance)
            frame.gsr_conductance = frame.seq >= 200 && keys.skin ? 0.55f : 0.2f;
        return true;
    }
};

struct AdaptiveInput {
    BiometricCalibrator calibration;
    EngagementFsm engagement;
    BiometricSample sample{};
    float load = 0;
    bool available = false;

    void Reset(bool synthetic) {
        CalibrationConfig config;
        if (synthetic) config.target_duration_ms = 2000;
        // Deliberate steering should not raise physiological difficulty.
        config.weight_motion = 0.f;
        calibration = BiometricCalibrator(config);
        Invalidate();
    }

    void Invalidate() {
        sample = {};
        load = 0;
        available = false;
        engagement.Reset();
    }

    void Receive(BiometricSample value, std::uint32_t now) {
        value.hr_valid &= std::isfinite(value.hr_bpm) && value.hr_bpm > 0.f;
        value.gsr_valid &= std::isfinite(value.gsr_conductance) &&
                           value.gsr_conductance >= 0.f && value.gsr_conductance <= 1.f;
        sample = value;
        const auto z = calibration.Ingest(sample, now);
        available = z.calibrated && !z.degraded && sample.imu_valid;
        if (!available) {
            load = 0;
            engagement.Reset();
            return;
        }
        engagement.Update(z.z_composite, now);
        load = static_cast<float>(engagement.CurrentTier()) / 3.f;
    }
};

} // namespace alive
