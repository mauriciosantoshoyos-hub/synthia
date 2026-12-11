// SPDX-License-Identifier: GPL-3.0-or-later
#include "final_mixer.h"

#include <algorithm>
#include <cmath>

namespace synth {

void FinalMixer::reset() {
    gr_ = 1.f;
    limiting_ = false;
}

void FinalMixer::mix(float* interleavedStereo, const float* const* left, const float* const* right, int frames,
                     int voiceCount) {
    const float master = dbToLin(masterDb_);
    limiting_ = false;
    for (int i = 0; i < frames; ++i) {
        float l = 0.f, r = 0.f;
        for (int v = 0; v < voiceCount; ++v) {
            const float g = dbToLin(levelDb_[v]);
            const float pan = pan_[v];
            const float gl = g * std::sqrt(clampf(0.5f * (1.f - pan), 0.f, 1.f));
            const float gr = g * std::sqrt(clampf(0.5f * (1.f + pan), 0.f, 1.f));
            l += left[v][i] * gl;
            r += right[v][i] * gr;
        }
        l *= master;
        r *= master;
        const float peak = std::max(std::fabs(l), std::fabs(r));
        if (peak > 1.f) {
            limiting_ = true;
            const float target = 1.f / peak;
            gr_ = std::min(gr_, target);
        } else {
            gr_ = gr_ + 0.002f * (1.f - gr_);
        }
        l = std::tanh(l * gr_);
        r = std::tanh(r * gr_);
        interleavedStereo[i * 2] = l;
        interleavedStereo[i * 2 + 1] = r;
    }
}

}  // namespace synth
