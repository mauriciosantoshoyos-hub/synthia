// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/final_mixer.h"

#include <algorithm>
#include <cmath>

namespace synth {
namespace {
constexpr float kCeiling = 0.98f;
}

void FinalMixer::prepare(float sampleRate) {
    for (int v = 0; v < kMaxTracks; ++v) {
        gainL_[v].prepare(sampleRate);
        gainR_[v].prepare(sampleRate);
    }
    recover_ = 1.f - std::exp(-1.f / (0.15f * sampleRate));
    reset();
}

void FinalMixer::reset() {
    limiter_ = 1.f;
    limiting_ = false;
    for (int v = 0; v < kMaxTracks; ++v) {
        gainL_[v].reset();
        gainR_[v].reset();
    }
}

bool FinalMixer::audible(int v, int trackCount) const {
    bool anySolo = false;
    for (int i = 0; i < trackCount; ++i) anySolo = anySolo || soloed(i);
    return !muted(v) && (!anySolo || soloed(v) || v >= trackCount);
}

FinalMixer::Gains FinalMixer::gains(int v, int inUse) const {
    const float g = audible(v, inUse) ? mixGain(masterDb_) * mixGain(levelDb_[v]) : 0.f;
    const float pan = pan_[v];
    return {g * std::sqrt(0.5f * (1.f - pan)), g * std::sqrt(0.5f * (1.f + pan))};  // equal power: -3 dB each side at the center
}

void FinalMixer::mix(float* out, const float* const* left, const float* const* right, int frames, int trackCount,
                     int inUse, const float* tape) {
    for (int v = 0; v < trackCount; ++v) {
        const Gains g = gains(v, inUse);
        gainL_[v].set(g.left);
        gainR_[v].set(g.right);
    }
    float lowest = 1.f;
    for (int i = 0; i < frames; ++i) {
        float l = tape ? tape[i * 2] : 0.f, r = tape ? tape[i * 2 + 1] : 0.f;
        for (int v = 0; v < trackCount; ++v) {
            l += left[v][i] * gainL_[v].next();
            r += right[v][i] * gainR_[v].next();
        }
        // Turn down at once, come back slowly. Below the ceiling the signal passes untouched.
        const float peak = std::max(std::fabs(l), std::fabs(r));
        limiter_ += recover_ * (1.f - limiter_);
        if (limiter_ > 0.9995f) limiter_ = 1.f;  // the steps get too small for a float to ever arrive
        if (peak * limiter_ > kCeiling) limiter_ = kCeiling / peak;
        lowest = std::min(lowest, limiter_);
        out[i * 2] = l * limiter_;
        out[i * 2 + 1] = r * limiter_;
    }
    limiting_ = lowest < 0.97f;
}

}  // namespace synth
