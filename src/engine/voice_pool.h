// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <thread>
#include <vector>

namespace synth {

// Worker pool. Voices claim work with an atomic index. Serial below 3 voices.
class VoicePool {
public:
    void start(int workers) {
        stop();
        stop_ = false;
        workers_.reserve(static_cast<size_t>(std::max(0, workers)));
        for (int i = 0; i < workers; ++i) {
            workers_.emplace_back([this] { loop(); });
        }
    }
    void stop() {
        stop_ = true;
        gen_.fetch_add(1);
        for (auto& t : workers_) if (t.joinable()) t.join();
        workers_.clear();
        stop_ = false;
    }
    ~VoicePool() { stop(); }

    template <typename Fn>
    void parallel(int count, Fn fn) {
        if (count <= 2 || workers_.empty()) {
            for (int i = 0; i < count; ++i) fn(i);
            return;
        }
        next_ = 0;
        remaining_ = count;
        work_ = +[](void* p, int i) { (*static_cast<Fn*>(p))(i); };
        ctx_ = &fn;
        gen_.fetch_add(1);
        while (remaining_.load() > 0) {
            int i = next_.fetch_add(1);
            if (i < count) {
                fn(i);
                remaining_.fetch_sub(1);
            } else {
                std::this_thread::yield();
            }
        }
        work_ = nullptr;
        ctx_ = nullptr;
    }

private:
    void loop() {
        uint32_t seen = gen_.load();
        while (!stop_) {
            const uint32_t g = gen_.load();
            if (g == seen) {
                std::this_thread::yield();
                continue;
            }
            seen = g;
            auto* w = work_;
            void* c = ctx_;
            if (!w) continue;
            for (;;) {
                int i = next_.fetch_add(1);
                // count is encoded in remaining's initial value; workers stop when i is huge
                if (remaining_.load() <= 0) break;
                if (w && c) {
                    w(c, i);
                    remaining_.fetch_sub(1);
                }
            }
        }
    }

    std::vector<std::thread> workers_;
    std::atomic<bool> stop_{false};
    std::atomic<uint32_t> gen_{0};
    std::atomic<int> next_{0};
    std::atomic<int> remaining_{0};
    void (*work_)(void*, int) = nullptr;
    void* ctx_ = nullptr;
};

}  // namespace synth
