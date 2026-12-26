// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/params.h"
#include "core/shared.h"
#include "notes/rates.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace synth {

constexpr int kSeqSteps = 32;
/// Rows of notes in a pattern. A step plays one note of each row, so together they are a chord.
constexpr int kSeqRows = 8;

struct SeqStep {
    bool on = false;
    uint8_t note = 60;
    uint8_t vel = 100;
    /// How long the note lasts, as a fraction of a step. 1 ties it to the next step.
    float gate = 0.5f;

    bool operator==(const SeqStep&) const = default;
};

/// @brief Return `s` with every field inside its allowed range.
inline SeqStep sanitizeStep(const SeqStep& s) {
    return {s.on, std::min<uint8_t>(s.note, 127), std::clamp<uint8_t>(s.vel, 1, 127),
            std::isfinite(s.gate) ? clampf(s.gate, 0.1f, 1.f) : 0.5f};
}

// A step travels between threads as one word, so the audio thread never sees half an edit.
inline uint32_t packStep(const SeqStep& in) {
    const SeqStep s = sanitizeStep(in);
    return (s.on ? 1u : 0u) | (static_cast<uint32_t>(s.note) << 1) | (static_cast<uint32_t>(s.vel) << 8) |
           (static_cast<uint32_t>(std::lround(s.gate * 1000.f)) << 16);
}
inline SeqStep unpackStep(uint32_t w) {
    return {(w & 1u) != 0, static_cast<uint8_t>((w >> 1) & 127u), static_cast<uint8_t>((w >> 8) & 127u),
            static_cast<float>(w >> 16) / 1000.f};
}

enum class SeqDirection { Forward, Reverse, PingPong, Random };

/// @brief Return the pattern position that a step of the beat grid plays.
///
/// It depends only on the place in the song. So sequencers that start at different times agree, and a
/// plugin plays the same steps wherever the host starts.
/// @param gridStep Step number, counted from beat 0. Negative during a host's count-in.
/// @param length   Steps in the pattern (1-32).
/// @param random   Generator state; only the Random direction uses it.
inline int seqPosition(SeqDirection dir, int64_t gridStep, int length, uint32_t random) {
    const int n = std::clamp(length, 1, kSeqSteps);
    const auto within = [&](int cycle) { return static_cast<int>(((gridStep % cycle) + cycle) % cycle); };
    switch (dir) {
        case SeqDirection::Reverse: return n - 1 - within(n);
        case SeqDirection::PingPong: {
            if (n < 2) return 0;
            const int k = within(2 * n - 2);
            return k < n ? k : 2 * n - 2 - k;
        }
        case SeqDirection::Random: return randomIndex(random, n);
        case SeqDirection::Forward: break;
    }
    return within(n);
}

inline constexpr const char* kSeqDirectionNames[] = {"Forward", "Reverse", "Ping-pong", "Random"};

// The ids are the preset file's keys.
inline const std::array<ParamInfo, 5> kSeqParams{{
    {"on", "On", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"length", "Length", 1, kSeqSteps, 16, "", ParamCurve::Linear, false, 1},
    {"rate", "Rate", 0, kStepRateCount - 1, kDefaultStepRate, "", ParamCurve::Linear, false, 1, kStepRateNames,
     kStepRateCount},
    {"direction", "Direction", 0, 3, 0, "", ParamCurve::Linear, false, 1, kSeqDirectionNames, 4},
    {"swing", "Swing", 0, 0.75f, 0, "%", ParamCurve::Linear, false},
}};

/// @brief Sequencer settings and steps. The track does the playing.
///
/// The track plays as many rows as it plays notes at once. Rows beyond that keep their notes and are silent.
class Sequencer final : public ParamOwner {
public:
    enum Param { POn, PLength, PRate, PDirection, PSwing, PCount };
    Sequencer() : ParamOwner(kSeqParams) { clearSteps(); }

    bool on() const { return flag(POn); }
    int length() const { return choice(PLength); }
    SeqDirection direction() const { return static_cast<SeqDirection>(choice(PDirection)); }

    SeqStep step(int i, int row = 0) const { return unpackStep(steps_[place(i, row)]); }
    void setStep(int i, const SeqStep& s, int row = 0) { steps_[place(i, row)] = packStep(s); }
    void clearSteps() {
        for (int row = 0; row < kSeqRows; ++row)
            for (int i = 0; i < kSeqSteps; ++i) setStep(i, SeqStep{}, row);
    }
    /// @brief Return every step, row by row, for putting them back later with setSteps().
    std::vector<SeqStep> steps() const {
        std::vector<SeqStep> all;
        for (int i = 0; i < kSeqSteps * kSeqRows; ++i) all.push_back(step(i % kSeqSteps, i / kSeqSteps));
        return all;
    }
    void setSteps(const std::vector<SeqStep>& all) {
        for (int i = 0; i < std::min(static_cast<int>(all.size()), kSeqSteps * kSeqRows); ++i)
            setStep(i % kSeqSteps, all[static_cast<std::size_t>(i)], i / kSeqSteps);
    }
    /// Whether no step has anything in it, not even one that is switched off or rests beyond the track's notes.
    bool empty() const {
        for (int i = 0; i < kSeqSteps * kSeqRows; ++i)
            if (!(step(i % kSeqSteps, i / kSeqSteps) == SeqStep{})) return false;
        return true;
    }
    /// How many rows are in use: up to the last one with a note that is switched on. At least 1.
    int usedRows() const {
        for (int row = kSeqRows - 1; row > 0; --row)
            for (int i = 0; i < kSeqSteps; ++i)
                if (step(i, row).on) return row + 1;
        return 1;
    }
    /// How many steps play something.
    int usedSteps() const {
        int n = 0;
        for (int i = 0; i < length(); ++i)
            for (int row = 0; row < kSeqRows; ++row)
                if (step(i, row).on) {
                    ++n;
                    break;
                }
        return n;
    }
    /// @brief Switch every note of a step off.
    void silenceStep(int i) {
        for (int row = 0; row < kSeqRows; ++row) {
            SeqStep s = step(i, row);
            s.on = false;
            setStep(i, s, row);
        }
    }
    /// @brief Switch one note on or off. A place that was never used gets a note that goes with the rest of the
    /// step: the rows stack up a major chord on the lowest row that sounds.
    void toggleStep(int i, int row) {
        constexpr std::array<int, kSeqRows> kStack{0, 4, 7, 12, 16, 19, 24, 28};
        SeqStep s = step(i, row);
        if (!s.on && row > 0 && s == SeqStep{})
            for (int below = 0; below < row; ++below)
                if (const SeqStep root = step(i, below); root.on) {
                    const int up = kStack[static_cast<std::size_t>(row)] - kStack[static_cast<std::size_t>(below)];
                    s = {false, static_cast<uint8_t>(std::min(127, root.note + up)), root.vel, root.gate};
                    break;
                }
        s.on = !s.on;
        setStep(i, s, row);
    }

    /// The step being played, for the panel. -1 while the sequencer is idle.
    int position() const { return position_; }
    void setPosition(int p) { position_ = p; }

    /// Whether the keys that are played fill the steps. It isn't part of a preset.
    bool recording() const { return recording_; }
    /// @brief Start or stop recording. While the sequencer stands still, it starts at step 1.
    void setRecording(bool on) {
        if (on && !recording_) cursor_ = 0;
        recording_ = on;
    }
    /// The step that the next key fills while the sequencer stands still.
    int cursor() const { return std::min<int>(cursor_, length() - 1); }
    void setCursor(int i) { cursor_ = std::clamp(i, 0, kSeqSteps - 1); }
    /// @brief Go on to the next step, and from the last one back to the first.
    void advanceCursor() { cursor_ = (cursor() + 1) % length(); }
    /// @brief Make the step at the cursor silent and go on to the next one.
    void enterRest() {
        silenceStep(cursor());
        advanceCursor();
    }

    /// @brief Put the note of one step on another one. A note that is there already takes the first one's place.
    /// @param copy Leave the first step as it is, and replace whatever is on the other.
    void moveStep(int from, int to, bool copy, int row = 0) {
        if (from == to) return;
        const SeqStep moved = step(from, row), there = step(to, row);
        setStep(to, moved, row);
        if (!copy) setStep(from, there, row);
    }

private:
    static std::size_t place(int i, int row) { return static_cast<std::size_t>((row & 7) * kSeqSteps + (i & 31)); }

    std::array<Shared<uint32_t>, static_cast<std::size_t>(kSeqSteps * kSeqRows)> steps_{};
    Shared<int> position_{-1};
    Shared<bool> recording_{false};
    Shared<int> cursor_{0};
};

}  // namespace synth
