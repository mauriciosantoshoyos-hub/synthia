// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/params.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace synth {

/// Loop notes are stored in this many ticks per quarter note.
constexpr int kLoopTicks = 480;

/// @brief One recorded note. Times are in ticks from the start of the loop.
struct LoopNote {
    int start = 0;
    int length = kLoopTicks / 4;
    uint8_t note = 60;
    uint8_t velocity = 100;
    bool operator==(const LoopNote&) const = default;
};

/// @brief Return when a loop note starts next, in quarter notes, strictly after `after`.
/// @param start  Where the note sits in the loop, in quarter notes.
/// @param length Length of the loop in quarter notes.
inline double nextLoopStart(double start, double length, double after) {
    double k = std::floor((after - start) / length);
    // The division may round to the wrong side of a start that falls exactly on `after`.
    while (start + k * length > after) k -= 1.0;
    while (start + k * length <= after) k += 1.0;
    return start + k * length;
}

/// @brief Return `beat` moved to the nearest line of a grid. A grid of 0 changes nothing.
inline double quantized(double beat, double grid) { return grid > 0.0 ? std::round(beat / grid) * grid : beat; }

inline constexpr const char* kLoopBarNames[] = {"1 bar", "2 bars", "4 bars", "8 bars"};
inline constexpr int kLoopBars[] = {1, 2, 4, 8};
inline constexpr const char* kQuantizeNames[] = {"Off", "1/32", "1/16", "1/8"};
inline constexpr double kQuantizeBeats[] = {0.0, 0.125, 0.25, 0.5};

inline constexpr std::array<ParamInfo, 4> kLooperParams{{
    {"on", "Loop", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"record", "Record", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"bars", "Length", 0, 3, 1, "", ParamCurve::Linear, false, 1, kLoopBarNames, 4},
    {"quantize", "Snap", 0, 3, 2, "", ParamCurve::Linear, false, 1, kQuantizeNames, 4},
}};

/// @brief A track's note loop: what was recorded, and whether it plays or records.
///
/// It is a plain list that Track plays and fills. Notes are single atomic words, so the panel can draw and
/// replace them while the audio thread uses them.
class Looper final : public ParamOwner {
public:
    enum Param { POn, PRecord, PBars, PQuantize, PCount };
    static constexpr int kCapacity = 256;

    Looper() : ParamOwner(kLooperParams) {}

    bool on() const { return flag(POn); }
    bool recording() const { return flag(PRecord); }
    /// Whether recording fills the loop. It is off for someone who only wants files.
    bool filling() const { return filling_; }
    void setFilling(bool on) { filling_ = on; }
    /// Length of the loop in quarter notes.
    double beats() const { return 4.0 * kLoopBars[choice(PBars)]; }
    double grid() const { return kQuantizeBeats[choice(PQuantize)]; }

    int size() const { return count_.load(std::memory_order_acquire); }
    LoopNote note(int i) const {
        const uint64_t w = notes_[static_cast<std::size_t>(std::clamp(i, 0, kCapacity - 1))].load(std::memory_order_relaxed);
        return {static_cast<int>(w & 0xFFFF), static_cast<int>((w >> 16) & 0xFFFF), static_cast<uint8_t>((w >> 32) & 127),
                static_cast<uint8_t>((w >> 40) & 127)};
    }
    std::vector<LoopNote> notes() const {
        std::vector<LoopNote> out;
        for (int i = 0; i < size(); ++i) out.push_back(note(i));
        return out;
    }

    /// @brief Add a note. Returns its index, or -1 when the loop is full.
    int add(const LoopNote& n) {
        int i = count_.load(std::memory_order_relaxed);
        if (i >= kCapacity) return -1;
        notes_[static_cast<std::size_t>(i)].store(packed(n), std::memory_order_relaxed);
        // If the panel cleared the loop at this very moment, the note goes with it.
        return count_.compare_exchange_strong(i, i + 1, std::memory_order_release) ? i : -1;
    }
    void clear() {
        count_.store(0, std::memory_order_release);
        generation_.fetch_add(1, std::memory_order_release);
    }
    /// Changes whenever the notes were replaced rather than added to.
    int generation() const { return generation_.load(std::memory_order_acquire); }
    void setNotes(const std::vector<LoopNote>& all) {
        clear();
        for (const LoopNote& n : all) add(n);
    }

    /// Where the loop is, 0..1, or -1 while it stands still. For the panel.
    float position() const { return position_; }
    void setPosition(float p) { position_ = p; }

private:
    static uint64_t packed(const LoopNote& n) {
        const auto ticks = [](int t) { return static_cast<uint64_t>(std::clamp(t, 0, 0xFFFF)); };
        return ticks(n.start) | (ticks(std::max(1, n.length)) << 16) | (static_cast<uint64_t>(n.note & 127) << 32) |
               (static_cast<uint64_t>(std::clamp<int>(n.velocity, 1, 127)) << 40);
    }
    std::array<std::atomic<uint64_t>, kCapacity> notes_{};
    std::atomic<int> count_{0};
    std::atomic<int> generation_{0};
    Shared<float> position_{-1.f};
    Shared<bool> filling_{true};
};

}  // namespace synth
