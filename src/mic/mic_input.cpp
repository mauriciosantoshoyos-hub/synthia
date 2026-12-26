// SPDX-License-Identifier: GPL-3.0-or-later
#include "mic/mic_input.h"

#include <algorithm>
#include <cmath>

namespace synth {
namespace {

/// A smooth curve through four neighbors, between the middle two.
float cubic(const float (&h)[4], float t) {
    if (t == 0.f) return h[1];
    const float a = 0.5f * (3.f * (h[1] - h[2]) + h[3] - h[0]), b = h[0] - 2.5f * h[1] + 2.f * h[2] - 0.5f * h[3], c = 0.5f * (h[2] - h[0]);
    return ((a * t + b) * t + c) * t + h[1];
}

}  // namespace

void MicInput::prepare(int block) {
    block_ = std::max(1, block);
    queue_.clear();
    running_ = correcting_ = false;
    between_ = 0.0;
    gain_ = 0.f;
    std::fill(std::begin(history_), std::end(history_), 0.f);
}

void MicInput::push(std::span<const float> mono) {
    inBlock_ = static_cast<int>(std::min<std::size_t>(mono.size(), 8192));
    float peak = peak_;
    for (const float raw : mono) {
        const float x = std::isfinite(raw) ? raw : 0.f;
        peak = std::max(peak, std::fabs(x));
        queue_.push(x);
    }
    peak_ = peak;
}

/// How much should be waiting when a block is fetched: the block itself, what may arrive late, and some to spare.
int MicInput::target() const {
    const int in = inBlock_;
    return block_ + in + std::max(block_, in) / 4;
}

void MicInput::pull(float* out, int frames) {
    const int have = queue_.size(), wanted = target(), larger = std::max(block_, inBlock_.get());
    float unused = 0.f;
    if (!running_ || have > wanted + 4 * larger) {  // at the start, and after something held everything up
        if (have < wanted) {
            std::fill(out, out + frames, 0.f);
            return;
        }
        for (int i = have; i > wanted; --i) queue_.pop(unused);
        running_ = true;
        correcting_ = false;
        average_ = static_cast<float>(wanted);
        gain_ = 0.f;
    }
    average_ += 0.02f * (static_cast<float>(queue_.size()) - average_);
    const float off = average_ - static_cast<float>(wanted);
    // Once it has to be corrected, it is brought back to the middle, so that this happens rarely.
    if (std::fabs(off) > 0.25f * static_cast<float>(larger)) correcting_ = true;
    if (std::fabs(off) < 0.03f * static_cast<float>(larger)) correcting_ = false;
    const double speed = !correcting_ ? 1.0 : 1.0 + static_cast<double>(std::clamp(0.004f * off / static_cast<float>(larger), -0.004f, 0.004f));
    const float step = 1.f / 200.f;
    for (int i = 0; i < frames; ++i) {
        gain_ = std::min(1.f, gain_ + step);
        out[i] = gain_ * cubic(history_, static_cast<float>(between_));
        between_ += speed;
        while (between_ >= 1.0) {
            float next = 0.f;
            if (!queue_.pop(next)) {
                running_ = false;  // wait until enough is there again
                between_ = 0.0;
                std::fill(out + i + 1, out + frames, 0.f);
                return;
            }
            for (int k = 0; k < 3; ++k) history_[k] = history_[k + 1];
            history_[3] = next;
            between_ -= 1.0;
        }
    }
}

}  // namespace synth
