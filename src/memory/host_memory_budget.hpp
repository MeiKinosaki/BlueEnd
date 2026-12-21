#pragma once

#include <atomic>
#include <cstdint>
#include <limits>

namespace blueend::memory {

// Tracks host-side allocations owned by emulator subsystems.
// This is separate from AddressSpace's guest-memory mapping limit.
class HostMemoryBudget {
public:
    explicit HostMemoryBudget(std::uint64_t limit_bytes) noexcept
        : limit_bytes_(limit_bytes) {}

    HostMemoryBudget(const HostMemoryBudget&) = delete;
    HostMemoryBudget& operator=(const HostMemoryBudget&) = delete;

    bool try_reserve(std::uint64_t bytes) noexcept {
        if (bytes == 0) return true;
        auto current = used_bytes_.load(std::memory_order_relaxed);
        for (;;) {
            if (current > limit_bytes_ || bytes > limit_bytes_ - current)
                return false;
            const auto next = current + bytes;
            if (used_bytes_.compare_exchange_weak(
                    current, next, std::memory_order_acq_rel,
                    std::memory_order_relaxed)) {
                auto peak = peak_bytes_.load(std::memory_order_relaxed);
                while (peak < next &&
                       !peak_bytes_.compare_exchange_weak(
                           peak, next, std::memory_order_relaxed,
                           std::memory_order_relaxed)) {}
                return true;
            }
        }
    }

    // Returns false rather than allowing accounting underflow.
    bool release(std::uint64_t bytes) noexcept {
        if (bytes == 0) return true;
        auto current = used_bytes_.load(std::memory_order_relaxed);
        for (;;) {
            if (bytes > current) return false;
            if (used_bytes_.compare_exchange_weak(
                    current, current - bytes, std::memory_order_acq_rel,
                    std::memory_order_relaxed))
                return true;
        }
    }

    std::uint64_t limit_bytes() const noexcept { return limit_bytes_; }
    std::uint64_t used_bytes() const noexcept {
        return used_bytes_.load(std::memory_order_acquire);
    }
    std::uint64_t available_bytes() const noexcept {
        const auto used = used_bytes();
        return used >= limit_bytes_ ? 0 : limit_bytes_ - used;
    }
    std::uint64_t peak_bytes() const noexcept {
        return peak_bytes_.load(std::memory_order_relaxed);
    }

private:
    const std::uint64_t limit_bytes_;
    std::atomic<std::uint64_t> used_bytes_{0};
    std::atomic<std::uint64_t> peak_bytes_{0};
};

} // namespace blueend::memory
