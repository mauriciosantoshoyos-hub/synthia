// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/params.h"
#include "core/shared.h"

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

inline constexpr const char* kLoopBarNames[] = {"1 bar", "2 bars", "4 bars", "8 bars", "16 bars", "32 bars", "64 bars"};
inline constexpr int kLoopBars[] = {1, 2, 4, 8, 16, 32, 64};
inline constexpr int kLoopBarCount = 7;
/// Loops that a track keeps side by side. They are called A to H.
inline constexpr int kLoopSlots = 8;
inline constexpr const char* kQuantizeNames[] = {"Off", "1/32", "1/16", "1/8"};
inline constexpr double kQuantizeBeats[] = {0.0, 0.125, 0.25, 0.5};

inline constexpr std::array<ParamInfo, 4> kLooperParams{{
    {"on", "Loop", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"record", "Record", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"bars", "Length", 0, kLoopBarCount - 1, 1, "", ParamCurve::Linear, false, 1, kLoopBarNames, kLoopBarCount},
    {"quantize", "Snap", 0, 3, 2, "", ParamCurve::Linear, false, 1, kQuantizeNames, 4},
}};

/// @brief A track's note loops: what was recorded, and whether one plays or records.
///
/// There are kLoopSlots of them. One is chosen; the panel shows it, Rec fills it, and the settings are its own.
/// Each is a plain list that Track plays and fills. Notes are single atomic words, so the panel can draw and
/// replace them while the audio thread uses them.
class Looper final : public ParamOwner {
public:
    enum Param { POn, PRecord, PBars, PQuantize, PCount };
    /// Notes in one loop. Enough for 64 bars of busy playing.
    static constexpr int kCapacity = 2048;

    Looper() : ParamOwner(kLooperParams) {}

    bool on() const { return flag(POn); }
    bool recording() const { return flag(PRecord); }
    /// Whether recording fills the loop. It is off for someone who only wants files.
    bool filling() const { return filling_; }
    void setFilling(bool on) { filling_ = on; }

    /// Which loop is chosen.
    int slot() const { return slot_; }
    /// @brief Choose another loop. Its length and snapping come with it.
    void select(int slot) {
        const int next = std::clamp(slot, 0, kLoopSlots - 1);
        if (next == slot_) return;
        at(slot_).bars = choice(PBars);
        at(slot_).quantize = choice(PQuantize);
        slot_ = next;
        setParam(PBars, static_cast<float>(at(next).bars.get()));
        setParam(PQuantize, static_cast<float>(at(next).quantize.get()));
    }
    /// Which of kLoopBars and of kQuantizeBeats a loop uses.
    int barsChoice(int slot) const { return slot == slot_ ? choice(PBars) : at(slot).bars.get(); }
    int quantizeChoice(int slot) const { return slot == slot_ ? choice(PQuantize) : at(slot).quantize.get(); }
    /// @brief Set the length and snapping of any loop.
    void setLength(int slot, int bars, int quantize) {
        if (slot == slot_) {
            setParam(PBars, static_cast<float>(bars));
            setParam(PQuantize, static_cast<float>(quantize));
            return;
        }
        at(slot).bars = std::clamp(bars, 0, kLoopBarCount - 1);
        at(slot).quantize = std::clamp(quantize, 0, 3);
    }

    /// Length of a loop in quarter notes.
    double beats(int slot) const { return 4.0 * kLoopBars[barsChoice(slot)]; }
    double beats() const { return beats(slot_); }
    double grid(int slot) const { return kQuantizeBeats[quantizeChoice(slot)]; }

    int size(int slot) const { return at(slot).count.load(std::memory_order_acquire); }
    int size() const { return size(slot_); }
    LoopNote note(int slot, int i) const {
        const uint64_t w = at(slot).notes[static_cast<std::size_t>(std::clamp(i, 0, kCapacity - 1))].load(std::memory_order_relaxed);
        return {static_cast<int>(w & 0xFFFFF), static_cast<int>((w >> 20) & 0xFFFFF), static_cast<uint8_t>((w >> 40) & 127),
                static_cast<uint8_t>((w >> 47) & 127)};
    }
    LoopNote note(int i) const { return note(slot_, i); }
    std::vector<LoopNote> notes(int slot) const {
        std::vector<LoopNote> out;
        for (int i = 0; i < size(slot); ++i) out.push_back(note(slot, i));
        return out;
    }
    std::vector<LoopNote> notes() const { return notes(slot_); }

    /// @brief Add a note. Returns its index, or -1 when the loop is full.
    int add(int slot, const LoopNote& n) {
        Slot& s = at(slot);
        int i = s.count.load(std::memory_order_relaxed);
        if (i >= kCapacity) return -1;
        s.notes[static_cast<std::size_t>(i)].store(packed(n), std::memory_order_relaxed);
        // If the panel cleared the loop at this very moment, the note goes with it.
        return s.count.compare_exchange_strong(i, i + 1, std::memory_order_release) ? i : -1;
    }
    int add(const LoopNote& n) { return add(slot_, n); }
    void clear(int slot) {
        at(slot).count.store(0, std::memory_order_release);
        at(slot).generation.fetch_add(1, std::memory_order_release);
    }
    void clear() { clear(slot_); }
    /// Changes whenever the notes were replaced rather than added to.
    int generation(int slot) const { return at(slot).generation.load(std::memory_order_acquire); }
    void setNotes(int slot, const std::vector<LoopNote>& all) {
        clear(slot);
        for (const LoopNote& n : all) add(slot, n);
    }
    void setNotes(const std::vector<LoopNote>& all) { setNotes(slot_, all); }

    /// Where the chosen loop is, 0..1, or -1 while it stands still. For the panel.
    float position() const { return position_; }
    void setPosition(float p) { position_ = p; }

private:
    struct Slot {
        std::array<std::atomic<uint64_t>, kCapacity> notes{};
        std::atomic<int> count{0};
        std::atomic<int> generation{0};
        Shared<int> bars{1};
        Shared<int> quantize{2};
    };
    Slot& at(int slot) { return slots_[static_cast<std::size_t>(slot & (kLoopSlots - 1))]; }
    const Slot& at(int slot) const { return slots_[static_cast<std::size_t>(slot & (kLoopSlots - 1))]; }

    static uint64_t packed(const LoopNote& n) {
        const auto ticks = [](int t) { return static_cast<uint64_t>(std::clamp(t, 0, 0xFFFFF)); };
        return ticks(n.start) | (ticks(std::max(1, n.length)) << 20) | (static_cast<uint64_t>(n.note & 127) << 40) |
               (static_cast<uint64_t>(std::clamp<int>(n.velocity, 1, 127)) << 47);
    }
    std::array<Slot, kLoopSlots> slots_{};
    Shared<int> slot_{0};
    Shared<float> position_{-1.f};
    Shared<bool> filling_{true};
};

/// @brief The letter of a loop: A to H.
inline const char* loopName(int slot) {
    constexpr const char* kNames[] = {"A", "B", "C", "D", "E", "F", "G", "H"};
    return kNames[slot & (kLoopSlots - 1)];
}

}  // namespace synth
