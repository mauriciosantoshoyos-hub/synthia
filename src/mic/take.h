// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "notes/looper.h"

namespace synth {

/// @brief One recording from the microphone, as long as the loop that it was made for.
///
/// The audio thread fills it sample by sample while the panel draws it and other threads read it, so each sample is
/// a lock-free value. Once closed, it never changes: recording again makes a new take.
class Take {
public:
    /// One entry of the picture stands for this many samples.
    static constexpr int kPeakFrames = 512;

    /// @param id     Its name in saved files, unique, made of letters, digits and dashes.
    /// @param frames How many samples it has.
    /// @param bpm    The tempo that it was sung to.
    Take(std::string id, int frames, float rate, float bpm)
        : id_(std::move(id)), frames_(std::max(1, frames)), rate_(rate), bpm_(bpm), samples_(new std::atomic<float>[static_cast<std::size_t>(frames_)]{}),
          peaks_(new std::atomic<float>[static_cast<std::size_t>(frames_ / kPeakFrames + 1)]{}) {}

    const std::string& id() const { return id_; }
    int frames() const { return frames_; }
    float rate() const { return rate_; }
    float bpm() const { return bpm_; }

    float at(int i) const { return samples_[static_cast<std::size_t>(i)].load(std::memory_order_relaxed); }
    /// @brief Write a sample. Going from one to the next keeps the picture right. One thread at a time.
    void put(int i, float x) {
        samples_[static_cast<std::size_t>(i)].store(x, std::memory_order_relaxed);
        std::atomic<float>& peak = peaks_[static_cast<std::size_t>(i / kPeakFrames)];
        const float before = i % kPeakFrames == 0 ? 0.f : peak.load(std::memory_order_relaxed);
        peak.store(std::max(before, std::fabs(x)), std::memory_order_relaxed);
        used_.store(std::max(used_.load(std::memory_order_relaxed), i + 1), std::memory_order_relaxed);
    }
    /// How many samples there are up to the last one that was written.
    int used() const { return used_.load(std::memory_order_relaxed); }

    /// Whether it waits for sound, or is being filled.
    bool open() const { return open_.load(std::memory_order_acquire); }
    void setOpen(bool on) { open_.store(on, std::memory_order_release); }

    /// @brief Return the loudest sample between two places, as shares of the whole. For pictures.
    float peak(double from, double to) const {
        const int last = (frames_ - 1) / kPeakFrames, count = last + 1;
        const int a = std::clamp(static_cast<int>(from * count), 0, last), b = std::clamp(static_cast<int>(std::ceil(to * count)), a + 1, count);
        float loudest = 0.f;
        for (int i = a; i < b; ++i) loudest = std::max(loudest, peaks_[static_cast<std::size_t>(i)].load(std::memory_order_relaxed));
        return loudest;
    }

private:
    std::string id_;
    int frames_;
    float rate_, bpm_;
    std::unique_ptr<std::atomic<float>[]> samples_, peaks_;
    std::atomic<int> used_{0};
    std::atomic<bool> open_{false};
};

using TakePtr = std::shared_ptr<Take>;
/// Takes by their ids. A saved setup only names them, so they travel beside it.
using Takes = std::map<std::string, TakePtr>;

/// @brief The takes of a track, one for each loop, A to H.
///
/// Any thread may change them. The audio thread reads them without waiting for anybody. A take that was replaced
/// goes away only when the audio thread has certainly let go of it.
class TakeSlots {
public:
    TakePtr get(int slot) const {
        const std::lock_guard lock(mutex_);
        return at(slot).now;
    }
    /// @brief Put a take into a loop, or take it out with nullptr. The old one can be brought back.
    void set(int slot, TakePtr take) {
        const std::lock_guard lock(mutex_);
        if (at(slot).now) at(slot).before = at(slot).now;
        put(slot, std::move(take));
    }
    /// @brief Put an edited take in the place of the one it was made from. The one before both stays the one that can
    /// be brought back.
    void swapIn(int slot, TakePtr take) {
        const std::lock_guard lock(mutex_);
        put(slot, std::move(take));
    }
    bool hasBefore(int slot) const {
        const std::lock_guard lock(mutex_);
        return at(slot).before != nullptr;
    }
    /// @brief Bring back what was there before. The two trade places.
    void bringBack(int slot) {
        const std::lock_guard lock(mutex_);
        const TakePtr now = at(slot).now, before = at(slot).before;
        if (!before) return;
        put(slot, before);
        at(slot).before = now;
    }
    /// @brief Replace all of them, with no way back.
    void setAll(const std::array<TakePtr, kLoopSlots>& takes) {
        const std::lock_guard lock(mutex_);
        for (int k = 0; k < kLoopSlots; ++k) {
            put(k, takes[static_cast<std::size_t>(k)]);
            retire(std::exchange(at(k).before, nullptr));
        }
    }

    /// @brief Free the takes that nobody needs any more. Call it now and then, but not from the audio thread.
    void tidy() {
        const std::lock_guard lock(mutex_);
        retire(nullptr);
    }

    // --- For the audio thread ---
    Take* live(int slot) const { return live_[static_cast<std::size_t>(slot & (kLoopSlots - 1))].load(std::memory_order_acquire); }
    /// @brief Tell that `frames` more samples were rendered.
    void tick(int frames) { clock_.fetch_add(static_cast<uint64_t>(frames), std::memory_order_release); }

private:
    struct Slot {
        TakePtr now, before;
    };
    Slot& at(int slot) { return slots_[static_cast<std::size_t>(slot & (kLoopSlots - 1))]; }
    const Slot& at(int slot) const { return slots_[static_cast<std::size_t>(slot & (kLoopSlots - 1))]; }
    void put(int slot, TakePtr take) {
        live_[static_cast<std::size_t>(slot & (kLoopSlots - 1))].store(take.get(), std::memory_order_release);
        retire(std::exchange(at(slot).now, std::move(take)));
    }
    void retire(TakePtr take) {
        const uint64_t now = clock_.load(std::memory_order_acquire);
        // The audio thread looks again with every block, and a fade that still plays the old one is short.
        constexpr uint64_t kSafe = 48000;
        std::erase_if(retired_, [&](const auto& r) { return now - r.second > kSafe; });
        if (take) retired_.emplace_back(std::move(take), now);
    }

    mutable std::mutex mutex_;
    std::array<Slot, kLoopSlots> slots_{};
    std::vector<std::pair<TakePtr, uint64_t>> retired_;
    std::array<std::atomic<Take*>, kLoopSlots> live_{};
    std::atomic<uint64_t> clock_{0};
};

}  // namespace synth
