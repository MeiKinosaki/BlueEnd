#pragma once

#include <atomic>
#include <cstdint>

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

// RAII reservation for buffers/caches: releases the budget automatically.
class HostMemoryReservation {
public:
    HostMemoryReservation() noexcept = default;
    HostMemoryReservation(HostMemoryBudget& budget, std::uint64_t bytes) noexcept
        : budget_(&budget), bytes_(bytes), reserved_(budget.try_reserve(bytes)) {
        if (!reserved_) {
            budget_ = nullptr;
            bytes_ = 0;
        }
    }

    ~HostMemoryReservation() { reset(); }

    HostMemoryReservation(const HostMemoryReservation&) = delete;
    HostMemoryReservation& operator=(const HostMemoryReservation&) = delete;

    HostMemoryReservation(HostMemoryReservation&& other) noexcept
        : budget_(other.budget_), bytes_(other.bytes_), reserved_(other.reserved_) {
        other.budget_ = nullptr;
        other.bytes_ = 0;
        other.reserved_ = false;
    }

    HostMemoryReservation& operator=(HostMemoryReservation&& other) noexcept {
        if (this == &other) return *this;
        reset();
        budget_ = other.budget_;
        bytes_ = other.bytes_;
        reserved_ = other.reserved_;
        other.budget_ = nullptr;
        other.bytes_ = 0;
        other.reserved_ = false;
        return *this;
    }

    bool valid() const noexcept { return reserved_; }
    std::uint64_t size_bytes() const noexcept { return reserved_ ? bytes_ : 0; }

    void reset() noexcept {
        if (reserved_ && budget_) budget_->release(bytes_);
        budget_ = nullptr;
        bytes_ = 0;
        reserved_ = false;
    }

private:
    HostMemoryBudget* budget_{};
    std::uint64_t bytes_{};
    bool reserved_{};
};

} // namespace blueend::memory
