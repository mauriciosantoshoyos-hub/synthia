// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/params.h"
#include "core/shared.h"
#include "notes/rates.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace synth {

constexpr int kSeqSteps = 32;

struct SeqStep {
    bool on = false;
    uint8_t note = 60;
    uint8_t vel = 100;
    /// How long the note lasts, as a fraction of a step. 1 ties it to the next step.
    float gate = 0.5f;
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

/// @brief Sequencer settings and steps. The voice does the playing.
class Sequencer final : public ParamOwner {
public:
    enum Param { POn, PLength, PRate, PDirection, PSwing, PCount };
    Sequencer() : ParamOwner(kSeqParams) { clearSteps(); }

    bool on() const { return flag(POn); }
    int length() const { return choice(PLength); }
    SeqDirection direction() const { return static_cast<SeqDirection>(choice(PDirection)); }

    SeqStep step(int i) const { return unpackStep(steps_[static_cast<std::size_t>(i & 31)]); }
    void setStep(int i, const SeqStep& s) { steps_[static_cast<std::size_t>(i & 31)] = packStep(s); }
    void clearSteps() {
        for (int i = 0; i < kSeqSteps; ++i) setStep(i, SeqStep{});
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
        SeqStep s = step(cursor());
        s.on = false;
        setStep(cursor(), s);
        advanceCursor();
    }

    /// @brief Put the note of one step on another one. A note that is there already takes the first one's place.
    /// @param copy Leave the first step as it is, and replace whatever is on the other.
    void moveStep(int from, int to, bool copy) {
        if (from == to) return;
        const SeqStep moved = step(from), there = step(to);
        setStep(to, moved);
        if (!copy) setStep(from, there);
    }

private:
    std::array<Shared<uint32_t>, kSeqSteps> steps_{};
    Shared<int> position_{-1};
    Shared<bool> recording_{false};
    Shared<int> cursor_{0};
};

}  // namespace synth
