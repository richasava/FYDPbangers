#pragma once

#include "AliveBiometricCalibration.h"
#include "AliveEngagementFsm.h"
#include <algorithm>
#include <cmath>
#include <optional>

namespace alive {

// Shared by the UE game-thread adapter and the unpaced host test.
// Sequence numbers wrap at 2^32. A held or duplicated packet never renews
// freshness. After a link timeout, allow a changed counter from a rebooted board.
struct FrameOrder {
    std::uint32_t last = 0;
    double received = -1.;
    bool Accept(std::uint32_t seq, double now, double timeout) {
        const std::uint32_t step = seq - last;
        if (received >= 0. && (step == 0 || (step >= 0x80000000u && now-received <= timeout))) return false;
        last = seq;
        received = now;
        return true;
    }
};

// Reject non-finite input before it can reach interpolation or angle unwinding.
// A gyro can integrate multiple full turns. Wrap that value in constant time.
inline bool ValidPose(float roll, float pitch, float yaw) {
    return std::isfinite(roll) && std::isfinite(pitch) && std::isfinite(yaw)
        && std::abs(roll) <= 360.f && std::abs(pitch) <= 360.f;
}

struct Controls {
    int roll = 0, pitch = 0, yaw = 0;
    bool heart = false, skin = false, center = false, drop = false;
    bool held = false, fine = false;
};

struct KeyboardDevice {
    BiometricSample frame{};
    bool armed = false;
    bool biometrics = true;
    std::uint32_t tick = 0;
    // Optional stop on a positive keyboard turn. Network poses bypass this device.
    std::optional<float> positiveYawStop;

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
            const float gain = keys.fine ? .25f : 1.f;
            const float r = frame.imu_roll + keys.roll * 0.45f * gain;
            const float p = frame.imu_pitch + keys.pitch * 0.45f * gain;
            const float scale = std::max(1.f, std::hypot(r, p) / 25.f);
            frame.imu_roll = r / scale;
            frame.imu_pitch = p / scale;
            float turn = keys.yaw * .6f * gain;
            if (turn > 0.f && positiveYawStop) {
                const float gap = std::remainder(*positiveYawStop - frame.imu_yaw, 360.f);
                if (gap >= 0.f && gap <= turn) turn = gap;
            }
            frame.imu_yaw = std::remainder(frame.imu_yaw + turn, 360.f);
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
        value.hr_valid &= std::isfinite(value.hr_bpm) && value.hr_bpm > 0.f && value.hr_bpm <= 300.f;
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
