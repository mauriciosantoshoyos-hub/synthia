// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>

namespace synth {

/// @brief One small value that the GUI thread writes and the audio thread reads (or the reverse).
///
/// Relaxed atomics are enough because every value stands alone: no reader infers anything about
/// one value from another. On x86 and ARM this costs the same as a plain load or store.
/// Copying is allowed so that owners stay plain value types.
template <typename T>
class Shared {
public:
    Shared() = default;
    Shared(T v) : v_(v) {}
    Shared(const Shared& o) : v_(o.get()) {}
    Shared& operator=(const Shared& o) {
        set(o.get());
        return *this;
    }
    Shared& operator=(T v) {
        set(v);
        return *this;
    }

    T get() const { return v_.load(std::memory_order_relaxed); }
    void set(T v) { v_.store(v, std::memory_order_relaxed); }
    operator T() const { return get(); }

    /// @brief Return the current value and store `v` in one step.
    T exchange(T v) { return v_.exchange(v, std::memory_order_relaxed); }

private:
    std::atomic<T> v_{};
    static_assert(std::atomic<T>::is_always_lock_free, "Shared values must be lock-free");
};

}  // namespace synth
