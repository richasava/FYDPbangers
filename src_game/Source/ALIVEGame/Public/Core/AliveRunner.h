#pragma once

#include <algorithm>
#include <cmath>

namespace alive {

// World units are virtual pixels. The same fixed-step rules drive UE and SiL.
struct Runner {
    static constexpr float Finish = 1680.f;
    static constexpr float SpeedLimit = 92.f;
    static constexpr int Hazards[] = {172, 343, 438, 631, 744, 937, 1034, 1190, 1294, 1452, 1560};
    float x = 24, y = 0, vx = 0, vy = 0;
    float shield = 0, immunity = 0;
    int health = 100, shards = 0;
    unsigned collected = 0;
    bool jumpReady = true;

    bool Done() const { return health <= 0 || x >= Finish; }
    static float Axis(float roll) {
        if (!std::isfinite(roll)) return 0.f;
        const float amount = std::clamp((std::abs(roll) - 3.f) / 12.f, 0.f, 1.f);
        return std::copysign(amount * amount * (3.f - 2.f * amount), roll);
    }

    // Fraction of a full shield restored per second, also displayed by the HUD.
    static float RechargeRate(float gsrRise, bool validGsr) {
        const float bonus = validGsr && std::isfinite(gsrRise) ? std::clamp(gsrRise / .3f, 0.f, 1.f) : 0.f;
        return .035f + .16f * bonus;
    }

    void Step(float roll, float pitch, float gsrRise, bool validGsr) {
        if (Done()) return;
        constexpr float dt = 0.01f;
        const float target = SpeedLimit * Axis(roll);
        vx += std::clamp(target - vx, -4.6f, 4.6f);
        x = std::clamp(x + vx * dt, 12.f, Finish);
        if (pitch < 4.f) jumpReady = true;
        if (std::isfinite(pitch) && pitch >= 9.f && jumpReady) {
            if (y == 0) vy = 157.f;
            jumpReady = false;
        }
        vy -= 380.f * dt;
        y = std::max(0.f, y + vy * dt);
        if (y == 0) vy = 0;

        // Rising baseline-relative conductance grants assistance, never a penalty.
        shield = std::min(1.f, shield + dt * RechargeRate(gsrRise, validGsr));
        immunity = std::max(0.f, immunity - dt);
        unsigned bit = 1;
        for (int h : Hazards) {
            if (std::abs(x - h) < 10 && y < 11 && immunity == 0) {
                if (shield >= 1) shield = 0;
                else health = std::max(0, health - 20);
                immunity = 1.f;
            }
            if (!(collected & bit) && std::abs(x - h) < 10 && y >= 18) {
                collected |= bit;
                ++shards;
            }
            bit <<= 1;
        }
    }
};

} // namespace alive
