// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/context.h"
#include "core/dsp.h"
#include "core/shared.h"

#include <cmath>
#include <cstdint>

namespace synth {

/// @brief A click on every beat, higher on the first of a bar, to record along to.
class Metronome {
public:
    void setOn(bool on) { on_ = on; }
    bool on() const { return on_; }

    /// @brief Add the clicks to a stereo buffer. Audio thread only.
    void process(float* interleaved, int frames, const Context& ctx) { run(interleaved, frames, ctx, on_); }
    /// @brief The same, even when the click is off: for counting in.
    void count(float* interleaved, int frames, const Context& ctx) { run(interleaved, frames, ctx, true); }

private:
    void run(float* interleaved, int frames, const Context& ctx, bool on) {
        if (!on || !ctx.playing || ctx.beatsPerSample <= 0.0) {
            left_ = 0;
            last_ = kNone;
            return;
        }
        for (int i = 0; i < frames; ++i) {
            const int64_t beat = static_cast<int64_t>(std::floor(ctx.beatStart + ctx.beatsPerSample * i + 1.0e-6));
            if (beat != last_) {
                // A beat that began before the click was switched on is over; wait for the next one.
                const bool fresh = last_ != kNone || std::fabs(ctx.beatStart - std::round(ctx.beatStart)) < 1.0e-6;
                last_ = beat;
                if (fresh) {
                    length_ = left_ = static_cast<int>(0.03f * ctx.sampleRate);
                    step_ = kTwoPi * (beat % 4 == 0 ? 1800.f : 1200.f) / ctx.sampleRate;
                    phase_ = 0.f;
                }
            }
            if (left_ == 0) continue;
            const float fade = static_cast<float>(left_--) / static_cast<float>(length_);
            const float click = 0.25f * fade * fade * std::sin(phase_);
            phase_ += step_;
            interleaved[2 * i] = clampf(interleaved[2 * i] + click, -1.f, 1.f);
            interleaved[2 * i + 1] = clampf(interleaved[2 * i + 1] + click, -1.f, 1.f);
        }
    }

    static constexpr int64_t kNone = INT64_MIN;
    Shared<bool> on_{false};
    int64_t last_ = kNone;
    int left_ = 0, length_ = 1;
    float phase_ = 0.f, step_ = 0.f;
};

}  // namespace synth
