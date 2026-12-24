// SPDX-License-Identifier: GPL-3.0-or-later
#include "modules/noise.h"

#include <algorithm>

namespace synth {
namespace {
constexpr const char* kColors[] = {"White", "Pink", "Brown"};
const std::array<ParamInfo, Noise::PCount> kParams{{
    {"noise.on", "On", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"noise.color", "Color", 0, 2, 0, "", ParamCurve::Linear, false, 1, kColors, 3},
}};
}  // namespace

Noise::Noise() : Module(kParams) {}

void Noise::prepare(float /*sampleRate*/, int /*maxBlock*/) { reset(); }

void Noise::reset() {
    std::fill(std::begin(b_), std::end(b_), 0.f);
    brown_ = 0.f;
}

float Noise::white() {
    rng_ = nextRandom(rng_);
    return static_cast<float>(static_cast<int32_t>(rng_)) * (1.f / 2147483648.f);
}

void Noise::process(AudioBlock& io, const Context& /*ctx*/) {
    float* out = io.mono();
    if (!out) return;
    if (!flag(POn)) {
        std::fill(out, out + io.numFrames, 0.f);
        return;
    }
    const int color = choice(PColor);
    for (int i = 0; i < io.numFrames; ++i) {
        const float w = white();
        float s = w;
        if (color == Pink) {
            // Paul Kellet's pink filter.
            b_[0] = 0.99886f * b_[0] + w * 0.0555179f;
            b_[1] = 0.99332f * b_[1] + w * 0.0750759f;
            b_[2] = 0.96900f * b_[2] + w * 0.1538520f;
            b_[3] = 0.86650f * b_[3] + w * 0.3104856f;
            b_[4] = 0.55000f * b_[4] + w * 0.5329522f;
            b_[5] = -0.7616f * b_[5] - w * 0.0168980f;
            s = (b_[0] + b_[1] + b_[2] + b_[3] + b_[4] + b_[5] + b_[6] + w * 0.5362f) * 0.11f;
            b_[6] = w * 0.115926f;
        } else if (color == Brown) {
            brown_ = clampf(brown_ + 0.02f * w, -1.f, 1.f) * 0.996f;
            s = brown_ * 3.5f;
        }
        out[i] = clampf(s, -1.f, 1.f);
    }
}

}  // namespace synth
