#pragma once

#include <cstdint>

namespace alive {

enum class EngagementTier : std::uint8_t {
    Calm     = 0,  /* Z < 0.5,       pacing target 45 s */
    Engaged  = 1,  /* 0.5 <= Z < 1.5, pacing target 30 s */
    Stressed = 2,  /* 1.5 <= Z < 2.5, pacing target 18 s */
    Panic    = 3   /* Z >= 2.5,      pacing target 10 s */
};

struct EngagementFsmConfig {
    float         thresh_engaged  = 0.5f;
    float         thresh_stressed = 1.5f;
    float         thresh_panic    = 2.5f;
    float         hysteresis      = 0.15f;  /* +/- 0.15 deadband (F6) */
    std::uint32_t cooldown_ms     = 2000;   /* 2 s minimum dwell between transitions */
};

/**
 * 4-Tier Engagement Finite State Machine (F6) with +/-0.15 hysteresis
 * and 2 s transition cooldown.
 */
class EngagementFsm {
public:
    explicit EngagementFsm(const EngagementFsmConfig& cfg = EngagementFsmConfig{});

    void Reset(EngagementTier initial_tier = EngagementTier::Calm);

    /**
     * Evaluate @p z_composite at virtual/host time @p now_ms.
     * Returns true iff a tier transition occurred on this update.
     */
    bool Update(float z_composite, std::uint32_t now_ms);

    EngagementTier CurrentTier() const noexcept { return tier_; }
    float TargetDurationSeconds() const noexcept { return DurationForTier(tier_); }
    std::uint32_t TransitionCount() const noexcept { return transition_count_; }
    std::uint32_t LastTransitionMs() const noexcept { return last_transition_ms_; }

    static float DurationForTier(EngagementTier tier) noexcept;
    static const char* TierName(EngagementTier tier) noexcept;

private:
    EngagementFsmConfig cfg_{};
    EngagementTier      tier_               = EngagementTier::Calm;
    bool                has_transitioned_   = false;
    std::uint32_t       last_transition_ms_ = 0;
    std::uint32_t       transition_count_   = 0;
};

} // namespace alive
