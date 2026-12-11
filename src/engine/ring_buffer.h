// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace synth {

// Single-producer, single-consumer lock-free ring. Capacity must be a power of 2.
template <typename T, std::size_t N>
class RingBuffer {
    static_assert((N & (N - 1)) == 0, "N must be a power of 2");

public:
    bool push(const T& v) {
        const uint32_t w = write_.load(std::memory_order_relaxed);
        const uint32_t n = (w + 1u) & mask_;
        if (n == read_.load(std::memory_order_acquire)) return false;
        buf_[w] = v;
        write_.store(n, std::memory_order_release);
        return true;
    }

    bool pop(T& out) {
        const uint32_t r = read_.load(std::memory_order_relaxed);
        if (r == write_.load(std::memory_order_acquire)) return false;
        out = buf_[r];
        read_.store((r + 1u) & mask_, std::memory_order_release);
        return true;
    }

    int size() const {
        const uint32_t w = write_.load(std::memory_order_acquire);
        const uint32_t r = read_.load(std::memory_order_acquire);
        return static_cast<int>((w - r) & mask_);
    }

    void clear() {
        read_.store(0, std::memory_order_relaxed);
        write_.store(0, std::memory_order_relaxed);
    }

private:
    static constexpr uint32_t mask_ = static_cast<uint32_t>(N - 1);
    T buf_[N]{};
    std::atomic<uint32_t> write_{0};
    std::atomic<uint32_t> read_{0};
};

}  // namespace synth
