#include "Core/AliveEngagementFsm.h"

namespace alive {

EngagementFsm::EngagementFsm(const EngagementFsmConfig& cfg) : cfg_(cfg) {}

void EngagementFsm::Reset(EngagementTier initial_tier) {
    tier_               = initial_tier;
    has_transitioned_   = false;
    last_transition_ms_ = 0;
    transition_count_   = 0;
}

float EngagementFsm::DurationForTier(EngagementTier tier) noexcept {
    switch (tier) {
    case EngagementTier::Calm:     return 45.0f;
    case EngagementTier::Engaged:  return 30.0f;
    case EngagementTier::Stressed: return 18.0f;
    case EngagementTier::Panic:    return 10.0f;
    default:                       return 45.0f;
    }
}

const char* EngagementFsm::TierName(EngagementTier tier) noexcept {
    switch (tier) {
    case EngagementTier::Calm:     return "Calm";
    case EngagementTier::Engaged:  return "Engaged";
    case EngagementTier::Stressed: return "Stressed";
    case EngagementTier::Panic:    return "Panic";
    default:                       return "Unknown";
    }
}

bool EngagementFsm::Update(float z_composite, std::uint32_t now_ms) {
    if (has_transitioned_ && (now_ms - last_transition_ms_) < cfg_.cooldown_ms) {
        return false;
    }

    const float h  = cfg_.hysteresis;
    const float t1 = cfg_.thresh_engaged;
    const float t2 = cfg_.thresh_stressed;
    const float t3 = cfg_.thresh_panic;

    EngagementTier next = tier_;

    /* Check upward transitions (must clear threshold + hysteresis) */
    if (tier_ < EngagementTier::Panic && z_composite >= (t3 + h)) {
        next = EngagementTier::Panic;
    } else if (tier_ < EngagementTier::Stressed && z_composite >= (t2 + h)) {
        next = EngagementTier::Stressed;
    } else if (tier_ < EngagementTier::Engaged && z_composite >= (t1 + h)) {
        next = EngagementTier::Engaged;
    }
    /* Check downward transitions (must drop below threshold - hysteresis) */
    else if (tier_ > EngagementTier::Calm && z_composite <= (t1 - h)) {
        next = EngagementTier::Calm;
    } else if (tier_ > EngagementTier::Engaged && z_composite <= (t2 - h)) {
        next = EngagementTier::Engaged;
    } else if (tier_ > EngagementTier::Stressed && z_composite <= (t3 - h)) {
        next = EngagementTier::Stressed;
    }

    if (next != tier_) {
        tier_               = next;
        has_transitioned_   = true;
        last_transition_ms_ = now_ms;
        transition_count_++;
        return true;
    }
    return false;
}

} // namespace alive
