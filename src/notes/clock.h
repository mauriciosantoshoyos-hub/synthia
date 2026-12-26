// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/dsp.h"
#include "core/shared.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <utility>

namespace synth {

/// @brief A block's place in musical time.
struct BeatSpan {
    double start = 0.0;
    double perSample = 0.0;
    bool restarted = false;
};

/// @brief The one tempo clock that every arpeggiator, sequencer and synced effect reads.
///
/// Any thread may set the tempo and transport. Only the audio thread calls advance() and syncTo().
class Clock {
public:
    /// @brief Set the tempo. Anything that isn't a number is ignored.
    void setBpm(float b) {
        if (std::isfinite(b)) bpm_ = clampf(b, 40.f, 240.f);
    }
    /// @brief Follow a plugin host's tempo, which may lie outside the panel's own range.
    void setHostBpm(double b) {
        if (std::isfinite(b)) bpm_ = static_cast<float>(std::clamp(b, 5.0, 999.0));
    }
    float bpm() const { return bpm_; }
    void setPlaying(bool p) { playing_ = p; }
    bool playing() const { return playing_; }
    /// @brief Play from beat 0, even if the transport is running already.
    void restart() {
        restart_ = true;
        playing_ = true;
    }

    /// @brief Choose where Play begins, in quarter notes. It goes there the next time.
    void setStart(double beat) { start_ = beat; }
    /// @brief Play from a place, once.
    void playFrom(double beat) {
        from_ = beat;
        restart();
    }
    /// Where the transport is, or -1 while it stands still. For the panel.
    double position() const { return shown_; }

    /// Where the next block begins, unless the transport is about to start or a host decides. Audio thread only.
    double beat() const { return beat_; }
    /// Whether the next block simply goes on from the last one. Audio thread only.
    bool goesOn() const { return playing_ && wasPlaying_ && !synced_ && !restart_; }
    /// @brief Go somewhere else with the next block, for a song that starts over. Audio thread only.
    void jumpTo(double beat) {
        beat_ = beat;
        jumped_ = true;
    }

    void reset() {
        beat_ = 0.0;
        shown_ = -1.0;
        jumped_ = false;
        wasPlaying_ = false;
        synced_ = false;
    }

    /// @brief Follow a plugin host: the next block starts at `beat` quarter notes.
    ///
    /// Positions that no song can have are ignored. Counting steps up to them would never end.
    void syncTo(double beat) {
        if (!(std::fabs(beat) < 1.0e8)) return;
        beat_ = beat;
        synced_ = true;
    }

    /// @brief Move on by `frames` samples and return the span they cover.
    ///
    /// Time always moves, so an arpeggiator works while the transport is stopped.
    /// Starting the transport goes back to beat 0, unless a host has just said where it is.
    BeatSpan advance(int frames, float sampleRate) {
        const bool now = playing_;
        const bool restarted = (restart_.exchange(false) || !wasPlaying_) && now;
        wasPlaying_ = now;
        if (restarted) {
            const double from = from_.exchange(-1.0);
            if (!synced_) beat_ = from >= 0.0 ? from : start_.get();
        }
        const bool jumped = std::exchange(jumped_, false);
        synced_ = false;
        const double perSample = sampleRate > 0.f ? static_cast<double>(bpm_) / (60.0 * sampleRate) : 0.0;
        const BeatSpan span{beat_, perSample, restarted || jumped};
        shown_ = now ? beat_ : -1.0;
        beat_ += perSample * frames;
        return span;
    }

private:
    Shared<float> bpm_{120.f};
    Shared<bool> playing_{true};
    std::atomic<bool> restart_{false};
    Shared<double> start_{0.0};
    Shared<double> from_{-1.0};   // for playFrom(), else -1
    Shared<double> shown_{-1.0};
    double beat_ = 0.0;
    bool jumped_ = false;
    bool wasPlaying_ = false;
    bool synced_ = false;
};

}  // namespace synth
