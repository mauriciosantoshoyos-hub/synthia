// SPDX-License-Identifier: GPL-3.0-or-later
#include "lfo.h"

#include "core/dsp.h"

#include <cmath>

namespace synth {

Lfo::Lfo(float depthMin, float depthMax, float depthDef, const char* depthUnit)
    : depth_(depthDef), depthMin_(depthMin), depthMax_(depthMax) {
    table_[POn] = {"lfo.on", "On", 0.f, 1.f, 0.f, "", ParamCurve::Linear, false};
    table_[PWave] = {"lfo.wave", "Wave", 0.f, 2.f, 0.f, "", ParamCurve::Linear, false};
    table_[PRate] = {"lfo.rate", "Rate", 0.1f, 20.f, 5.f, "Hz", ParamCurve::Log, true};
    table_[PDepth] = {"lfo.depth", "Depth", depthMin, depthMax, depthDef, depthUnit, ParamCurve::Linear, true};
    table_[PVolDepth] = {"lfo.vol", "Volume", 0.f, 1.f, 0.f, "%", ParamCurve::Linear, true};
}

void Lfo::prepare(float sampleRate, int /*maxBlock*/) {
    sr_ = sampleRate;
    reset();
}

void Lfo::reset() { phase_ = 0.f; }

void Lfo::process(AudioBlock& io, const Context& /*ctx*/) {
    float* out = io.mono();
    if (!out) return;
    const float dt = rate_ / sr_;
    const int wave = static_cast<int>(std::lround(clampf(wave_, 0.f, 2.f)));
    const float twoPi = 6.283185307179586f;
    for (int i = 0; i < io.numFrames; ++i) {
        float s = 0.f;
        if (on_ >= 0.5f) {
            if (wave == Sine) s = std::sin(twoPi * phase_);
            else if (wave == Tri) s = 4.f * std::fabs(phase_ - 0.5f) - 1.f;
            else s = phase_ < 0.5f ? 1.f : -1.f;
        }
        out[i] = s;
        phase_ = wrap01(phase_ + dt);
    }
}

const ParamInfo* Lfo::paramTable(int& count) const {
    count = PCount;
    return table_;
}

void Lfo::setParam(int index, float value) {
    switch (index) {
        case POn:
            on_ = value >= 0.5f ? 1.f : 0.f;
            break;
        case PWave:
            wave_ = clampf(value, 0.f, 2.f);
            break;
        case PRate:
            rate_ = clampf(value, 0.1f, 20.f);
            break;
        case PDepth:
            depth_ = clampf(value, depthMin_, depthMax_);
            break;
        case PVolDepth:
            volDepth_ = clampf(value, 0.f, 1.f);
            break;
        default:
            break;
    }
}

float Lfo::param(int index) const {
    switch (index) {
        case POn:
            return on_;
        case PWave:
            return wave_;
        case PRate:
            return rate_;
        case PDepth:
            return depth_;
        case PVolDepth:
            return volDepth_;
        default:
            return 0.f;
    }
}

}  // namespace synth
