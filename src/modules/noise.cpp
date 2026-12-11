// SPDX-License-Identifier: GPL-3.0-or-later
#include "noise.h"

#include "core/dsp.h"

#include <cstdint>

namespace synth {

namespace {
const ParamInfo kNoiseParams[] = {
    {"noise.on", "On", 0.f, 1.f, 0.f, "", ParamCurve::Linear, false},
    {"noise.color", "Color", 0.f, 2.f, 0.f, "", ParamCurve::Linear, false},
};
}  // namespace

void Noise::prepare(float /*sampleRate*/, int /*maxBlock*/) { reset(); }

void Noise::reset() {
    b0_ = b1_ = b2_ = b3_ = b4_ = b5_ = b6_ = 0.f;
    brown_ = 0.f;
}

float Noise::white() {
    rng_ = rng_ * 1664525u + 1013904223u;
    return static_cast<float>(static_cast<int32_t>(rng_)) * (1.f / 2147483648.f);
}

void Noise::process(AudioBlock& io, const Context& /*ctx*/) {
    float* out = io.mono();
    if (!out) return;
    if (on_ < 0.5f) {
        for (int i = 0; i < io.numFrames; ++i) out[i] = 0.f;
        return;
    }
    const int color = static_cast<int>(std::lround(clampf(color_, 0.f, 2.f)));
    for (int i = 0; i < io.numFrames; ++i) {
        const float w = white();
        float s = w;
        if (color == Pink) {
            b0_ = 0.99886f * b0_ + w * 0.0555179f;
            b1_ = 0.99332f * b1_ + w * 0.0750759f;
            b2_ = 0.96900f * b2_ + w * 0.1538520f;
            b3_ = 0.86650f * b3_ + w * 0.3104856f;
            b4_ = 0.55000f * b4_ + w * 0.5329522f;
            b5_ = -0.7616f * b5_ - w * 0.0168980f;
            s = (b0_ + b1_ + b2_ + b3_ + b4_ + b5_ + b6_ + w * 0.5362f) * 0.11f;
            b6_ = w * 0.115926f;
        } else if (color == Brown) {
            brown_ = clampf(brown_ + 0.02f * w, -1.f, 1.f);
            brown_ *= 0.996f;
            s = brown_ * 3.5f;
        }
        out[i] = clampf(s, -1.f, 1.f);
    }
}

const ParamInfo* Noise::paramTable(int& count) const {
    count = PCount;
    return kNoiseParams;
}

void Noise::setParam(int index, float value) {
    if (index == POn) on_ = value >= 0.5f ? 1.f : 0.f;
    if (index == PColor) color_ = clampf(value, 0.f, 2.f);
}

float Noise::param(int index) const {
    if (index == POn) return on_;
    if (index == PColor) return color_;
    return 0.f;
}

}  // namespace synth
