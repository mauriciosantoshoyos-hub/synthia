// SPDX-License-Identifier: GPL-3.0-or-later
#include "modules/svf_filter.h"

#include <cmath>

namespace synth {
namespace {
const std::array<ParamInfo, FilterBank::PCount> kParams{{
    {"lp.on", "Low-pass", 0, 1, 1, "", ParamCurve::Linear, false, 1},
    {"lp.cutoff", "Cutoff", 20, 20000, 2400, "Hz", ParamCurve::Log},
    {"lp.res", "Res", 0, 1, 0.3f, "%"},
    {"hp.on", "High-pass", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"hp.cutoff", "Cutoff", 20, 20000, 80, "Hz", ParamCurve::Log},
    {"hp.res", "Res", 0, 1, 0, "%"},
    {"bp.on", "Band-pass", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"bp.cutoff", "Cutoff", 20, 20000, 1000, "Hz", ParamCurve::Log},
    {"bp.res", "Res", 0, 1, 0.2f, "%"},
    {"filt.vel", "Vel", 0, 4, 0, "oct"},
}};
constexpr int kPerFilter = 3;  // on, cutoff, resonance

/// Damping for the resonance knob: Q runs from 0.5 to 20.
float resonanceToK(float res) { return 1.f / (0.5f + res * 19.5f); }
}  // namespace

float filterGain(FilterType type, float hz, float cutoffHz, float res) {
    const float w = hz / std::max(cutoffHz, 1.f);
    const float k = resonanceToK(res);
    const float mag = 1.f / std::sqrt((1.f - w * w) * (1.f - w * w) + k * k * w * w);
    if (type == FilterType::LowPass) return mag;
    return type == FilterType::HighPass ? w * w * mag : w * mag;
}

float FilterBank::Section::tick(FilterType type, float x, float g, float damping) {
    const float a1 = 1.f / (1.f + g * (g + damping));
    const float a2 = g * a1;
    const float a3 = g * a2;
    const float v3 = x - ic2;
    const float v1 = a1 * ic1 + a2 * v3;
    const float v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2.f * v1 - ic1;
    ic2 = 2.f * v2 - ic2;
    if (type == FilterType::LowPass) return v2;
    return type == FilterType::BandPass ? v1 : x - damping * v1 - v2;
}

FilterBank::FilterBank() : Module(kParams) {}

void FilterBank::prepare(float sampleRate, int /*maxBlock*/) {
    sr_ = sampleRate;
    for (Section& s : sections_) {
        s.cutoff.prepare(sampleRate);
        s.k.prepare(sampleRate);
        s.gain.prepare(sampleRate);
    }
    dry_.prepare(sampleRate);
    velOct_.prepare(sampleRate);
    reset();
}

void FilterBank::reset() {
    for (Section& s : sections_) {
        s.clear();
        s.cutoff.reset();
        s.k.reset();
        s.gain.reset();
    }
    dry_.reset();
    velOct_.reset();
    mod_ = nullptr;
    modN_ = 0;
}

void FilterBank::process(AudioBlock& io, const Context& /*ctx*/) {
    float* x = io.mono();
    if (!x) return;
    constexpr FilterType types[3] = {FilterType::LowPass, FilterType::HighPass, FilterType::BandPass};
    int active = 0;
    for (int f = 0; f < 3; ++f) active += flag(f * kPerFilter) ? 1 : 0;

    // Each path fades in and out, so switching a filter never clicks.
    dry_.set(active == 0 ? 1.f : 0.f);
    velOct_.set(param(PVelOct) * velocity_);
    bool running[3];
    for (int f = 0; f < 3; ++f) {
        Section& s = sections_[f];
        s.cutoff.set(param(f * kPerFilter + 1));
        s.k.set(resonanceToK(param(f * kPerFilter + 2)));
        s.gain.set(flag(f * kPerFilter) ? 1.f / static_cast<float>(active) : 0.f);
        running[f] = s.gain.current > 0.f || s.gain.target > 0.f;
        if (!running[f]) s.clear();
    }

    const float maxHz = sr_ * 0.45f;
    for (int i = 0; i < io.numFrames; ++i) {
        const float oct = velOct_.next() + ((mod_ && i < modN_) ? mod_[i] : 0.f);
        const float mul = oct == 0.f ? 1.f : std::exp2(oct);
        const float in = x[i];
        float sum = in * dry_.next();
        for (int f = 0; f < 3; ++f) {
            if (!running[f]) continue;
            Section& s = sections_[f];
            const float hz = clampf(s.cutoff.next() * mul, 20.f, maxHz);
            const float g = std::tan(0.5f * kTwoPi * hz / sr_);
            sum += s.tick(types[f], in, g, s.k.next()) * s.gain.next();
        }
        x[i] = sum;
    }
}

}  // namespace synth
