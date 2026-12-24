// SPDX-License-Identifier: GPL-3.0-or-later
#include "modules/lfo.h"

#include <cmath>

namespace synth {
namespace {
constexpr const char* kWaves[] = {"Sine", "Tri", "Square"};
const std::array<ParamInfo, Lfo::PCount - 1> kPitchParams{{  // no volume control
    {"lfo.on", "On", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"lfo.wave", "Wave", 0, 2, 0, "", ParamCurve::Linear, false, 1, kWaves, 3},
    {"lfo.rate", "Rate", 0.1f, 20, 5, "Hz", ParamCurve::Log},
    {"lfo.depth", "Depth", 0, 1200, 10, "ct"},
}};
const std::array<ParamInfo, Lfo::PCount> kCutoffParams{{
    {"lfo.on", "On", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"lfo.wave", "Wave", 0, 2, 0, "", ParamCurve::Linear, false, 1, kWaves, 3},
    {"lfo.rate", "Rate", 0.1f, 20, 5, "Hz", ParamCurve::Log},
    {"lfo.depth", "Cutoff", 0, 4, 0, "oct"},
    {"lfo.vol", "Volume", 0, 1, 0, "%"},
}};

std::span<const ParamInfo> paramsFor(Lfo::Target target) {
    if (target == Lfo::Target::Pitch) return kPitchParams;
    return kCutoffParams;
}
}  // namespace

float lfoValue(int wave, float phase) {
    if (wave == Lfo::Sine) return std::sin(kTwoPi * phase);
    if (wave == Lfo::Tri) return 1.f - 4.f * std::fabs(wrap01(phase + 0.25f) - 0.5f);
    return phase < 0.5f ? 1.f : -1.f;
}

Lfo::Lfo(Target target) : Module(paramsFor(target)) {}

void Lfo::prepare(float sampleRate, int /*maxBlock*/) {
    sr_ = sampleRate;
    reset();
}

void Lfo::reset() { phase_ = 0.f; }

void Lfo::process(AudioBlock& io, const Context& /*ctx*/) {
    float* out = io.mono();
    if (!out) return;
    const float dt = param(PRate) / sr_;
    const int wave = choice(PWave);
    for (int i = 0; i < io.numFrames; ++i) {
        out[i] = lfoValue(wave, phase_);
        phase_ = wrap01(phase_ + dt);
    }
}

}  // namespace synth
