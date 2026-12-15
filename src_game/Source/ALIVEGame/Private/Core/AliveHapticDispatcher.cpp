#include "Core/AliveHapticDispatcher.h"

#include <algorithm>

namespace alive {

HapticDispatcher::HapticDispatcher(const HapticDispatcherConfig& cfg) : cfg_(cfg) {}

void HapticDispatcher::Reset() {
    pending_.clear();
    recent_.clear();
    active_           = false;
    active_priority_  = 0;
    active_until_ms_  = 0;
    seq_order_        = 0;
    dispatched_count_ = 0;
    dedup_count_      = 0;
    preempt_count_    = 0;
    last_rtt_ms_      = 0;
    max_rtt_ms_       = 0;
}

bool HapticDispatcher::Submit(const HapticRequest& req, std::uint32_t now_ms) {
    if (req.duration_ms == 0 || req.intensity == 0) {
        return false;
    }

    /* Check recent dedup window WITHOUT mutating state before acceptance */
    RecentEvent* existing_recent = nullptr;
    for (auto& r : recent_) {
        if (r.event_id == req.event_id) {
            if ((now_ms - r.last_ms) < cfg_.dedup_window_ms) {
                dedup_count_++;
                return false;
            }
            existing_recent = &r;
            break;
        }
    }

    /* Also deduplicate if the same event_id is already pending in the queue */
    for (auto& p : pending_) {
        if (p.req.event_id == req.event_id) {
            if (req.priority > p.req.priority || req.intensity > p.req.intensity) {
                p.req = req;
            }
            dedup_count_++;
            return false;
        }
    }

    if (pending_.size() >= cfg_.max_pending) {
        /* Evict lowest-priority item if incoming has higher priority */
        auto min_it = std::min_element(pending_.begin(), pending_.end(),
            [](const PendingEntry& a, const PendingEntry& b) {
                return a.req.priority < b.req.priority;
            });
        if (min_it == pending_.end() || req.priority <= min_it->req.priority) {
            return false; /* Queue full and rejected: do NOT poison recent_ dedup table */
        }
        *min_it = PendingEntry{req, now_ms, seq_order_++};
    } else {
        pending_.push_back(PendingEntry{req, now_ms, seq_order_++});
    }

    /* Record accepted event_id in recent_ dedup table (prune stale if table grows large) */
    if (existing_recent) {
        existing_recent->last_ms = now_ms;
    } else {
        if (recent_.size() >= 64) {
            recent_.erase(
                std::remove_if(recent_.begin(), recent_.end(),
                    [&](const RecentEvent& r) { return (now_ms - r.last_ms) >= cfg_.dedup_window_ms; }),
                recent_.end());
        }
        recent_.push_back(RecentEvent{req.event_id, now_ms});
    }
    return true;
}

bool HapticDispatcher::PollDispatch(std::uint32_t now_ms, HapticDispatchRecord& out) {
    if (active_ && static_cast<std::int32_t>(now_ms - active_until_ms_) >= 0) {
        active_ = false;
    }

    if (pending_.empty()) {
        return false;
    }

    /* Find highest-priority (FIFO tie-break) pending request */
    auto best_it = std::max_element(pending_.begin(), pending_.end(),
        [](const PendingEntry& a, const PendingEntry& b) {
            if (a.req.priority != b.req.priority) {
                return a.req.priority < b.req.priority;
            }
            return a.order > b.order; /* smaller order = earlier = better */
        });

    if (active_) {
        if (best_it->req.priority <= active_priority_) {
            return false; /* wait for current effect to finish */
        }
        preempt_count_++;
    }

    HapticRequest chosen = best_it->req;
    if (chosen.intensity > 255u) {
        chosen.intensity = 255u;
    }
    pending_.erase(best_it);

    active_          = true;
    active_priority_ = chosen.priority;
    active_until_ms_ = now_ms + chosen.duration_ms;
    dispatched_count_++;

    out.request       = chosen;
    out.dispatched_ms = now_ms;
    return true;
}

void HapticDispatcher::RecordAck(std::uint32_t dispatched_ms, std::uint32_t ack_ms) {
    const std::uint32_t rtt = ack_ms - dispatched_ms;
    last_rtt_ms_ = rtt;
    if (rtt > max_rtt_ms_) {
        max_rtt_ms_ = rtt;
    }
}

} // namespace alive
