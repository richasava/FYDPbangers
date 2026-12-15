#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace alive {

/**
 * Lock-free single-producer / single-consumer (SPSC) fixed-capacity ring buffer.
 *
 * Pure C++17 (no UE5 dependencies) so both UE5 and host unit/E2E tests compile
 * the exact same implementation. Default Capacity = 256 slots (holds 2.56 s of
 * 100 Hz telemetry, surviving 5 FPS / 200 ms game-thread stalls with zero loss).
 */
template <typename T, std::size_t Capacity = 256>
class RingBuffer {
    static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0,
                  "RingBuffer Capacity must be a power of two >= 2");

public:
    RingBuffer() noexcept = default;

    RingBuffer(const RingBuffer&) = delete;
    RingBuffer& operator=(const RingBuffer&) = delete;

    /** Producer thread: push one item. Returns false and increments DroppedCount if full. */
    bool TryPush(const T& item) noexcept {
        const std::size_t w = write_idx_.load(std::memory_order_relaxed);
        const std::size_t r = read_idx_.load(std::memory_order_acquire);
        const std::size_t used = w - r;
        if (used >= Capacity) {
            dropped_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }

        storage_[w & kMask] = item;
        write_idx_.store(w + 1, std::memory_order_release);

        const std::size_t new_used = used + 1;
        std::size_t prev_hwm = high_water_.load(std::memory_order_relaxed);
        while (new_used > prev_hwm &&
               !high_water_.compare_exchange_weak(prev_hwm, new_used, std::memory_order_relaxed)) {
        }
        return true;
    }

    /** Consumer thread: pop oldest item. Returns false if empty. */
    bool TryPop(T& out) noexcept {
        const std::size_t r = read_idx_.load(std::memory_order_relaxed);
        const std::size_t w = write_idx_.load(std::memory_order_acquire);
        if (r == w) {
            return false;
        }

        out = storage_[r & kMask];
        read_idx_.store(r + 1, std::memory_order_release);
        return true;
    }

    /**
     * Consumer thread: drain all currently queued items, keeping the newest in @p out.
     * Returns number of items drained (0 if empty).
     */
    std::size_t DrainLatest(T& out) noexcept {
        std::size_t count = 0;
        T tmp{};
        while (TryPop(tmp)) {
            out = tmp;
            ++count;
        }
        return count;
    }

    std::size_t Size() const noexcept {
        const std::size_t r = read_idx_.load(std::memory_order_acquire);
        const std::size_t w = write_idx_.load(std::memory_order_acquire);
        return (w >= r) ? (w - r) : 0;
    }

    bool Empty() const noexcept { return Size() == 0; }
    bool Full() const noexcept { return Size() >= Capacity; }
    static constexpr std::size_t MaxCapacity() noexcept { return Capacity; }

    std::uint64_t DroppedCount() const noexcept {
        return dropped_.load(std::memory_order_relaxed);
    }

    std::size_t HighWaterMark() const noexcept {
        return high_water_.load(std::memory_order_relaxed);
    }

    /** Non-concurrent reset (call only when producer/consumer are quiescent). */
    void Reset() noexcept {
        read_idx_.store(0, std::memory_order_relaxed);
        write_idx_.store(0, std::memory_order_relaxed);
        dropped_.store(0, std::memory_order_relaxed);
        high_water_.store(0, std::memory_order_relaxed);
    }

private:
    static constexpr std::size_t kMask = Capacity - 1;

    std::array<T, Capacity> storage_{};
    alignas(64) std::atomic<std::size_t> write_idx_{0};
    std::atomic<std::uint64_t> dropped_{0};
    std::atomic<std::size_t>   high_water_{0};
    alignas(64) std::atomic<std::size_t> read_idx_{0};
};

} // namespace alive
