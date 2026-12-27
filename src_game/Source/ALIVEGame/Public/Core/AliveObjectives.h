#pragma once

#include <algorithm>
#include <cmath>

namespace alive {

// Only valid time spent in the basin goal contributes. Leaving it is a pause.
struct BasinScore {
    static constexpr double GoalSeconds = 5.;
    double seconds = 0.;

    void Step(double dt, bool inside) {
        if (inside && dt > 0.) seconds = std::min(GoalSeconds, seconds + dt);
    }
    float Fraction() const { return static_cast<float>(seconds / GoalSeconds); }
    bool Complete() const { return seconds >= GoalSeconds; }
};

// Degrees relative to the device pose at the start of the round. The same
// interval drives scoring, the illuminated arc and the directions on the HUD.
struct DefusalDial {
    static constexpr float Low = 8.f;
    static constexpr float High = 22.f;
    static constexpr float Center = (Low + High) * .5f;
    static constexpr float GraceSeconds = .18f;
    float held = 0.f;
    float outside = 0.f;

    static bool Contains(float yaw) { return yaw >= Low && yaw <= High; }
    static bool TurnRight(float yaw) { return std::remainder(Center - yaw, 360.f) > 0.f; }

    bool Step(float yaw, float dt) {
        if (Contains(yaw)) {
            outside = 0.f;
            held += dt;
            return true;
        }
        // Brief edge jitter pauses the hold. Moving well clear resets it immediately.
        outside += dt;
        if (outside >= GraceSeconds || yaw < Low-3.f || yaw > High+3.f) held = 0.f;
        return false;
    }
};

} // namespace alive
