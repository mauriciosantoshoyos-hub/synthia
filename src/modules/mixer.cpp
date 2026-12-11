// SPDX-License-Identifier: GPL-3.0-or-later
#include "mixer.h"

#include "core/dsp.h"

namespace synth {

namespace {
const ParamInfo kMixParams[] = {
    {"mix.osc", "Osc", 0.f, 1.f, 0.8f, "%", ParamCurve::Linear, true},
    {"mix.noise", "Noise", 0.f, 1.f, 0.f, "%", ParamCurve::Linear, true},
};
}  // namespace

void Mixer::prepare(float /*sr*/, int /*maxBlock*/) { reset(); }
void Mixer::reset() {
    noise_ = nullptr;
    noiseN_ = 0;
}

void Mixer::process(AudioBlock& io, const Context& /*ctx*/) {
    float* x = io.mono();
    if (!x) return;
    for (int i = 0; i < io.numFrames; ++i) {
        const float n = (noise_ && i < noiseN_) ? noise_[i] : 0.f;
        x[i] = x[i] * oscLvl_ + n * noiseLvl_;
    }
}

const ParamInfo* Mixer::paramTable(int& count) const {
    count = PCount;
    return kMixParams;
}

void Mixer::setParam(int index, float value) {
    if (index == POsc) oscLvl_ = clampf(value, 0.f, 1.f);
    if (index == PNoise) noiseLvl_ = clampf(value, 0.f, 1.f);
}

float Mixer::param(int index) const {
    if (index == POsc) return oscLvl_;
    if (index == PNoise) return noiseLvl_;
    return 0.f;
}

}  // namespace synth
