// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/context.h"
#include "core/shared.h"
#include "mic/take.h"
#include "notes/looper.h"

#include <array>
#include <string>

namespace synth {

/// @brief What a track plays when its sound comes from the microphone: takes instead of notes.
///
/// Everything behind it, from the filters to the mixer, is the track's own.
class MicPart {
public:
    // --- Any thread ---
    /// Whether the track is a mic track.
    bool on() const { return on_; }
    void setOn(bool on) { on_ = on; }
    /// Whether the singer hears themselves through the track. Never saved: with speakers, it can howl.
    bool hears() const { return hears_; }
    void setHears(bool on) { hears_ = on; }
    TakeSlots& takes() { return takes_; }
    const TakeSlots& takes() const { return takes_; }
    /// @brief Make a take ready to be filled. It begins as a copy of the one that is there, so that a short
    /// recording replaces only what was sung over.
    /// @param beats Length of the loop in quarter notes.
    void begin(int slot, double beats, float rate, float bpm, std::string id);
    /// How many recordings began so far. For the panel, which puts a new one on the timeline.
    int recordings() const { return recordings_; }
    /// Whether the microphone is being written into a take now.
    bool writing() const { return writing_; }

    // --- Audio thread ---
    void reset();
    /// What the transport asks for from some beat on.
    struct Part {
        bool playing = false;  // whether the transport runs
        bool take = false;     // whether a take plays
        int slot = 0;
        double from = 0.0;     // where its first round began, in quarter notes
    };
    /// @brief Start and stop recording and playing as asked. Call it before each piece of a block.
    /// @param beat   Where the piece begins.
    /// @param jumped Whether the transport went somewhere else.
    void follow(const Part& part, double beat, bool jumped, const Context& ctx, Looper& looper);
    /// @brief Return in how many samples follow() has to be called again.
    int until() const;
    /// @brief Render a piece, and take in what the microphone brought.
    /// @param mic Sound for this piece, or nullptr.
    void process(float* out, const float* mic, int frames, float sampleRate);
    /// Whether anything can be heard, now or in the next moment.
    bool sounding() const { return heads_[0].take || heads_[1].take || hears_ || hearGain_ > 0.f; }

private:
    /// A place in a take that is being played.
    struct Head {
        Take* take = nullptr;
        double at = 0.0, length = 0.0;  // in samples of the take
        double step = 1.0;
        float gain = 0.f;
        bool leaving = false;
        float next(float ramp);
    };
    struct Writer {
        Take* take = nullptr;
        int slot = 0;
        int at = 0;        // where the next sample goes
        int skip = 0;      // sound that is still from before the recording
        int count = 0;     // samples written
        int elapsed = 0;   // since it began
        int left = -1;     // samples to go after it was stopped, or -1
        double beats = 0.0;
    };
    void followWriter(const Part& part, double beat, bool jumped, const Context& ctx, Looper& looper);
    void write(const float* mic, int frames);

    Shared<bool> on_{false}, hears_{false}, writing_{false};
    Shared<int> recordings_{0};
    TakeSlots takes_;
    std::array<Head, 2> heads_{};  // the one that plays, and the one before it while it fades
    Writer writer_{};
    int late_ = 0;
    float hearGain_ = 0.f;
};

}  // namespace synth
