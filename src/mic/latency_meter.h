// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/dsp.h"
#include "core/shared.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace synth {

/// @brief Measures how late the microphone is: it plays clicks and listens for them.
///
/// What a singer hears was rendered a while ago, and what they sing arrives a while later. The two together are
/// what a click needs from here to the speakers, through the air and back.
class LatencyMeter {
public:
    /// @brief Begin. Any thread.
    void start() {
        failed_ = false;
        result_ = -1;
        wanted_ = true;
        running_ = true;
    }
    bool running() const { return running_; }
    /// @brief Return the delay in samples, once, when a measurement has succeeded.
    std::optional<int> takeResult() {
        const int r = result_.exchange(-1);
        return r >= 0 ? std::optional(r) : std::nullopt;
    }
    /// @brief Tell, once, that the clicks weren't heard.
    bool takeFailure() { return failed_.exchange(false); }

    /// @brief Play and listen. Audio thread only.
    /// @param stereo Where the clicks go.
    /// @param mic    What the microphone brought for this block.
    void process(float* stereo, const float* mic, int frames, float sampleRate) {
        if (!running_) return;
        const int window = static_cast<int>(0.7f * sampleRate), length = static_cast<int>(0.003f * sampleRate);
        if (wanted_.exchange(false)) {
            at_ = -window / 2;  // first listen to how noisy the room is
            click_ = 0;
            noise_ = 0.f;
            clear();
        }
        for (int i = 0; i < frames; ++i, ++at_) {
            const float x = std::fabs(mic[i]);
            if (at_ < 0) {
                noise_ = std::max(noise_, x);
                continue;
            }
            if (at_ < length) {
                const float click = 0.7f * std::sin(kTwoPi * 2000.f * static_cast<float>(at_) / sampleRate) * (1.f - static_cast<float>(at_) / static_cast<float>(length));
                stereo[2 * i] += click;
                stereo[2 * i + 1] += click;
            }
            // The sound rises within a few waves. Half of the loudest is near enough to its beginning.
            if (x > loudest_ * 2.f) begin_ = at_;
            loudest_ = std::max(loudest_, x);
            if (at_ + 1 < window) continue;
            heard_[static_cast<std::size_t>(click_)] = loudest_ > std::max(0.004f, 3.f * noise_) ? begin_ : -1;
            clear();
            at_ = -1;
            if (++click_ == static_cast<int>(heard_.size())) return finish(sampleRate);
        }
    }

private:
    void clear() {
        loudest_ = 0.f;
        begin_ = 0;
    }
    void finish(float sampleRate) {
        std::array<int, 5> sorted = heard_;
        std::sort(sorted.begin(), sorted.end());
        const int middle = sorted[2];
        const int close = static_cast<int>(0.003f * sampleRate);
        const auto agree = std::count_if(sorted.begin(), sorted.end(), [&](int h) { return h >= 0 && std::abs(h - middle) <= close; });
        if (middle >= 0 && agree >= 3) result_ = middle;
        else failed_ = true;
        running_ = false;
    }

    Shared<bool> running_{false}, wanted_{false}, failed_{false};
    Shared<int> result_{-1};
    // audio thread
    std::array<int, 5> heard_{};
    int at_ = 0, click_ = 0, begin_ = 0;
    float loudest_ = 0.f, noise_ = 0.f;
};

}  // namespace synth
