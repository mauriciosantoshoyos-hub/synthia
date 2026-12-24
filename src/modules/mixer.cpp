// SPDX-License-Identifier: GPL-3.0-or-later
#include "modules/mixer.h"

namespace synth {
namespace {
const std::array<ParamInfo, Mixer::PCount> kParams{{
    {"mix.osc", "Osc", 0, 1, 0.8f, "%"},
    {"mix.noise", "Noise", 0, 1, 0, "%"},
}};
}  // namespace

Mixer::Mixer() : Module(kParams) {}

void Mixer::prepare(float sampleRate, int /*maxBlock*/) {
    osc_.prepare(sampleRate);
    noiseLevel_.prepare(sampleRate);
    reset();
}

void Mixer::reset() {
    osc_.reset();
    noiseLevel_.reset();
    noise_ = nullptr;
    noiseN_ = 0;
}

void Mixer::process(AudioBlock& io, const Context& /*ctx*/) {
    float* x = io.mono();
    if (!x) return;
    osc_.set(param(POsc));
    noiseLevel_.set(param(PNoise));
    for (int i = 0; i < io.numFrames; ++i) {
        const float n = (noise_ && i < noiseN_) ? noise_[i] : 0.f;
        x[i] = x[i] * osc_.next() + n * noiseLevel_.next();
    }
}

}  // namespace synth
