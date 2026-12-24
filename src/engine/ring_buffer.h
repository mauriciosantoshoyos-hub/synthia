// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace synth {

/// @brief A lock-free queue between one writing and one reading thread. It holds N - 1 items.
template <typename T, std::size_t N>
class RingBuffer {
    static_assert((N & (N - 1)) == 0, "N must be a power of 2");

public:
    /// @brief Add an item. Returns false, dropping it, when the queue is full.
    bool push(const T& v) {
        const uint32_t w = write_.load(std::memory_order_relaxed);
        const uint32_t n = (w + 1u) & mask_;
        if (n == read_.load(std::memory_order_acquire)) return false;
        buf_[w] = v;
        write_.store(n, std::memory_order_release);
        return true;
    }

    /// @brief Take the oldest item into `out`. Returns false when there is none.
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

    /// @brief Throw away everything that is waiting. Only the reading side may call this.
    void clear() { read_.store(write_.load(std::memory_order_acquire), std::memory_order_release); }

private:
    static constexpr uint32_t mask_ = static_cast<uint32_t>(N - 1);
    T buf_[N]{};
    std::atomic<uint32_t> write_{0};
    std::atomic<uint32_t> read_{0};
};

}  // namespace synth
