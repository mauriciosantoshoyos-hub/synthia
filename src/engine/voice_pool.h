// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/denormals.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

#if defined(__linux__)
#include <pthread.h>
#include <sched.h>
#endif

namespace synth {

/// @brief A fixed set of threads that render voices side by side (spec: "Parallel voice rendering").
///
/// Threads are created by start(), never while audio runs. run() uses no locks and allocates nothing.
/// Job number, item count and next item share one atomic word, so a thread that wakes up late can't
/// take an item from a job it knows nothing about.
class VoicePool {
public:
    VoicePool() = default;
    VoicePool(const VoicePool&) = delete;
    VoicePool& operator=(const VoicePool&) = delete;
    ~VoicePool() { stop(); }

    void start(int workers) {
        stop();
        stopping_ = false;
        for (int i = 0; i < workers; ++i) threads_.emplace_back([this] { work(); });
    }
    void stop() {
        stopping_ = true;
        wake_.fetch_add(1);
        wake_.notify_all();
        for (std::thread& t : threads_) t.join();
        threads_.clear();
    }
    int workers() const { return static_cast<int>(threads_.size()); }

    /// @brief Call `fn(0)` to `fn(count - 1)`, spread over the threads, and return when all are done.
    template <typename Fn>
    void run(int count, Fn& fn) {
        call_.store([](void* f, int i) { (*static_cast<Fn*>(f))(i); }, std::memory_order_relaxed);
        target_.store(&fn, std::memory_order_relaxed);
        remaining_.store(count, std::memory_order_relaxed);
        const uint64_t job = (ticket_.load(std::memory_order_relaxed) >> 32) + 1;
        ticket_.store((job << 32) | (static_cast<uint64_t>(count) << 16), std::memory_order_release);
        wake_.fetch_add(1, std::memory_order_release);
        wake_.notify_all();
        takeItems();
        // Whatever is left is already being rendered elsewhere, so the wait is short. After a moment of
        // spinning, sleep: a real-time thread that only yields never lets an ordinary worker finish when
        // both share a core.
        int left = remaining_.load(std::memory_order_acquire);
        for (int spins = 0; left > 0; left = remaining_.load(std::memory_order_acquire))
            if (++spins > 200) remaining_.wait(left, std::memory_order_acquire);
    }

private:
    void takeItems() {
        uint64_t t = ticket_.load(std::memory_order_acquire);
        while ((t & 0xFFFF) < ((t >> 16) & 0xFFFF)) {
            if (!ticket_.compare_exchange_weak(t, t + 1, std::memory_order_acq_rel, std::memory_order_acquire))
                continue;
            // The claim succeeded, so this job can't end before the fetch_sub below: both reads are current.
            const auto call = call_.load(std::memory_order_relaxed);
            call(target_.load(std::memory_order_relaxed), static_cast<int>(t & 0xFFFF));
            if (remaining_.fetch_sub(1, std::memory_order_acq_rel) == 1) remaining_.notify_one();
            t = ticket_.load(std::memory_order_acquire);
        }
    }

    void work() {
        const ScopedNoDenormals noDenormals;
#if defined(__linux__)
        // Best effort: without real-time permission (rtkit or the audio group) this quietly does nothing.
        sched_param priority{};
        priority.sched_priority = 5;
        (void)pthread_setschedparam(pthread_self(), SCHED_FIFO, &priority);
#endif
        uint32_t seen = wake_.load(std::memory_order_acquire);
        while (!stopping_) {
            takeItems();
            wake_.wait(seen, std::memory_order_acquire);
            seen = wake_.load(std::memory_order_acquire);
        }
    }

    using Call = void (*)(void*, int);
    std::vector<std::thread> threads_;
    std::atomic<bool> stopping_{false};
    std::atomic<uint32_t> wake_{0};
    std::atomic<uint64_t> ticket_{0};  // job number << 32 | item count << 16 | next item
    std::atomic<int> remaining_{0};
    std::atomic<Call> call_{nullptr};
    std::atomic<void*> target_{nullptr};
};

}  // namespace synth
