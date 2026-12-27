#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace alive {

struct HapticRequest {
    std::uint32_t event_id    = 0;
    std::uint32_t intensity   = 0;  /* 0-255 */
    std::uint32_t duration_ms = 0;
    std::uint8_t  priority    = 0;  /* higher value = higher priority */
};

struct HapticDispatchRecord {
    HapticRequest request{};
    std::uint32_t dispatched_ms = 0;
};

struct HapticDispatcherConfig {
    std::uint32_t dedup_window_ms = 100;  /* suppress duplicate event_id within window */
    std::size_t   max_pending     = 16;
};

/**
 * Priority-deduplicating Haptic Dispatcher (F7, N7 <150 ms RTT).
 *
 * - Deduplicates identical event_ids within dedup_window_ms (safe under MQTT QoS 1).
 * - Orders pending commands by priority (highest first; FIFO tie-break).
 * - Higher-priority requests immediately preempt an active lower-priority effect.
 * - Tracks RTT when BAU/sim confirms actuation via RecordAck().
 */
class HapticDispatcher {
public:
    explicit HapticDispatcher(const HapticDispatcherConfig& cfg = HapticDispatcherConfig{});

    void Reset();

    /** Submit a haptic event at @p now_ms. Returns false if deduplicated or dropped. */
    bool Submit(const HapticRequest& req, std::uint32_t now_ms);

    /**
     * Poll for the next command ready to transmit over MQTT/WCL at @p now_ms.
     * Returns true and fills @p out when a command should be dispatched now.
     */
    bool PollDispatch(std::uint32_t now_ms, HapticDispatchRecord& out);

    /** Record actuation/ACK timestamp to track end-to-end RTT (N7 <150 ms). */
    void RecordAck(std::uint32_t dispatched_ms, std::uint32_t ack_ms);

    std::size_t   PendingCount() const noexcept { return pending_.size(); }
    std::uint32_t DispatchedCount() const noexcept { return dispatched_count_; }
    std::uint32_t DeduplicatedCount() const noexcept { return dedup_count_; }
    std::uint32_t PreemptedCount() const noexcept { return preempt_count_; }
    std::uint32_t LastRttMs() const noexcept { return last_rtt_ms_; }
    std::uint32_t MaxRttMs() const noexcept { return max_rtt_ms_; }

private:
    struct PendingEntry {
        HapticRequest req{};
        std::uint32_t enqueued_ms = 0;
        std::uint64_t order       = 0;
    };

    struct RecentEvent {
        std::uint32_t event_id = 0;
        std::uint32_t last_ms  = 0;
    };

    HapticDispatcherConfig cfg_{};
    std::vector<PendingEntry> pending_{};
    std::vector<RecentEvent>  recent_{};

    bool          active_           = false;
    std::uint8_t  active_priority_  = 0;
    std::uint32_t active_until_ms_  = 0;

    std::uint64_t seq_order_        = 0;
    std::uint32_t dispatched_count_ = 0;
    std::uint32_t dedup_count_      = 0;
    std::uint32_t preempt_count_    = 0;
    std::uint32_t last_rtt_ms_      = 0;
    std::uint32_t max_rtt_ms_       = 0;
};

} // namespace alive
