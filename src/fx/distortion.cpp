// SPDX-License-Identifier: GPL-3.0-or-later
#include "distortion.h"
#include <cmath>
namespace synth {
namespace {
const ParamInfo kDist[] = {
    {"dist.on", "On", 0, 1, 0, "", ParamCurve::Linear, false},
    {"dist.mode", "Mode", 0, 2, 0, "", ParamCurve::Linear, false},
    {"dist.drive", "Drive", 0, 1, 0.25f, "%", ParamCurve::Linear, true},
    {"dist.tone", "Tone", 500, 12000, 4000, "Hz", ParamCurve::Log, true},
    {"dist.mix", "Mix", 0, 1, 1, "%", ParamCurve::Linear, true},
};
const ParamInfo kCrush[] = {
    {"crush.on", "On", 0, 1, 0, "", ParamCurve::Linear, false},
    {"crush.rate", "Rate", 500, 48000, 12000, "Hz", ParamCurve::Log, true},
    {"crush.bits", "Bits", 1, 16, 8, "", ParamCurve::Linear, true},
    {"crush.mix", "Mix", 0, 1, 1, "%", ParamCurve::Linear, true},
};
float shape(float x, int mode) {
    if (mode == 0) return std::tanh(x);
    if (mode == 1) return clampf(x, -1.f, 1.f);
    return std::tanh(x) + 0.15f * std::tanh(3.f * x);  // fuzz-ish
}
}  // namespace

void DistortionFx::prepare(float sr, int) { sr_ = sr; reset(); }
void DistortionFx::reset() { lpL_ = lpR_ = 0; }
void DistortionFx::process(float* l, float* r, int n, const Context&) {
    if (!on()) return;
    const int mode = static_cast<int>(std::lround(mode_));
    const float drive = dbToLin(drive_ * 36.f);
    const float comp = 1.f / (1.f + drive * 0.15f);
    const float g = 1.f - std::exp(-6.2831853f * toneHz_ / sr_);
    for (int i = 0; i < n; ++i) {
        // 2x oversample: mid-point + current
        auto sh = [&](float x) {
            const float a = shape(x * drive, mode);
            const float b = shape(x * drive, mode);
            return 0.5f * (a + b) * comp;
        };
        float wl = sh(l[i]), wr = sh(r[i]);
        lpL_ += g * (wl - lpL_);
        lpR_ += g * (wr - lpR_);
        l[i] = lerp(l[i], lpL_, mix_);
        r[i] = lerp(r[i], lpR_, mix_);
    }
}
const ParamInfo* DistortionFx::paramTable(int& c) const { c = PCount; return kDist; }
void DistortionFx::setParam(int i, float v) {
    if (i == POn) on_ = v >= 0.5f;
    else if (i == PMode) mode_ = clampf(v, 0, 2);
    else if (i == PDrive) drive_ = clampf(v, 0, 1);
    else if (i == PTone) toneHz_ = clampf(v, 500, 12000);
    else if (i == PMix) mix_ = clampf(v, 0, 1);
}
float DistortionFx::param(int i) const {
    switch (i) {
        case POn: return on_;
        case PMode: return mode_;
        case PDrive: return drive_;
        case PTone: return toneHz_;
        case PMix: return mix_;
        default: return 0;
    }
}

void BitcrusherFx::prepare(float sr, int) { sr_ = sr; reset(); }
void BitcrusherFx::reset() { holdL_ = holdR_ = acc_ = 0; }
void BitcrusherFx::process(float* l, float* r, int n, const Context&) {
    if (!on()) return;
    const float step = rate_ / sr_;
    const float levels = std::pow(2.f, bits_) - 1.f;
    for (int i = 0; i < n; ++i) {
        acc_ += step;
        if (acc_ >= 1.f) {
            acc_ -= 1.f;
            holdL_ = std::round(l[i] * levels) / levels;
            holdR_ = std::round(r[i] * levels) / levels;
        }
        l[i] = lerp(l[i], holdL_, mix_);
        r[i] = lerp(r[i], holdR_, mix_);
    }
}
const ParamInfo* BitcrusherFx::paramTable(int& c) const { c = PCount; return kCrush; }
void BitcrusherFx::setParam(int i, float v) {
    if (i == POn) on_ = v >= 0.5f;
    else if (i == PRate) rate_ = clampf(v, 500, 48000);
    else if (i == PBits) bits_ = clampf(v, 1, 16);
    else if (i == PMix) mix_ = clampf(v, 0, 1);
}
float BitcrusherFx::param(int i) const {
    switch (i) {
        case POn: return on_;
        case PRate: return rate_;
        case PBits: return bits_;
        case PMix: return mix_;
        default: return 0;
    }
}
}  // namespace synth
