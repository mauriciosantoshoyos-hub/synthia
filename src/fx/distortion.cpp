// SPDX-License-Identifier: GPL-3.0-or-later
#include "fx/distortion.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace synth {
namespace {
constexpr const char* kModes[] = {"Soft", "Hard", "Fuzz"};
const std::array<ParamInfo, DistortionFx::PCount> kDistParams{{
    {"dist.on", "On", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"dist.mode", "Mode", 0, 2, 0, "", ParamCurve::Linear, false, 1, kModes, 3},
    {"dist.drive", "Drive", 0, 1, 0.25f, "%"},
    {"dist.tone", "Tone", 500, 12000, 4000, "Hz", ParamCurve::Log},
    {"dist.mix", "Mix", 0, 1, 1, "%"},
}};
const std::array<ParamInfo, BitcrusherFx::PCount> kCrushParams{{
    {"crush.on", "On", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"crush.rate", "Rate", 500, 48000, 12000, "Hz", ParamCurve::Log},
    {"crush.bits", "Bits", 1, 16, 8, ""},
    {"crush.mix", "Mix", 0, 1, 1, "%"},
}};

float shape(float x, int mode) {
    if (mode == 0) return std::tanh(x);
    if (mode == 1) return clampf(x, -1.f, 1.f);
    constexpr float bias = 0.6f;  // off-center, so the two halves clip differently: even harmonics
    return std::tanh(x + bias) - std::tanh(bias);
}

// A typical track peaks near this level; the curve keeps it equally loud at any drive.
constexpr float kReferenceLevel = 0.5f;

float compensation(int mode, float gain) {
    const float up = shape(kReferenceLevel * gain, mode), down = -shape(-kReferenceLevel * gain, mode);
    return 2.f * kReferenceLevel / (up + down);
}
float driveGain(float drive) { return dbToLin(drive * 36.f); }

using HalfbandTaps = std::array<float, 2 * Oversampler2x::kHalf>;

/// Windowed-sinc half-band filter. Every second tap is zero, so only the others are stored.
HalfbandTaps halfbandTaps() {
    HalfbandTaps h{};
    const int n = static_cast<int>(h.size());
    for (int i = 0; i < n; ++i) {
        const float d = static_cast<float>(2 * i - (n - 1));  // odd distance from the center tap
        const float u = 0.5f + 0.5f * d / static_cast<float>(n);
        const float window = 0.42f - 0.5f * std::cos(kTwoPi * u) + 0.08f * std::cos(2.f * kTwoPi * u);
        h[static_cast<std::size_t>(i)] = std::sin(0.25f * kTwoPi * d) / (0.5f * kTwoPi * d) * window;
    }
    const float sum = std::accumulate(h.begin(), h.end(), 0.f);
    for (float& t : h) t *= 0.5f / sum;
    return h;
}
const HalfbandTaps kTaps = halfbandTaps();

template <typename History>
void shiftIn(History& h, float x) {
    std::copy_backward(h.begin(), h.end() - 1, h.end());
    h[0] = x;
}
template <typename History>
float convolve(const History& h) {
    return std::inner_product(h.begin(), h.end(), kTaps.begin(), 0.f);
}
}  // namespace

float distort(float x, int mode, float drive) {
    const float gain = driveGain(drive);
    return shape(x * gain, mode) * compensation(mode, gain);
}

float crushBits(float x, float bits) {
    const float levels = std::exp2(bits - 1.f);
    return std::round(x * levels) / levels;
}

void Oversampler2x::reset() {
    in_.fill(0.f);
    even_.fill(0.f);
    odd_.fill(0.f);
}

std::array<float, 2> Oversampler2x::up(float x) {
    shiftIn(in_, x);
    return {2.f * convolve(in_), in_[kHalf - 1]};
}

float Oversampler2x::down(float first, float second) {
    shiftIn(even_, first);
    const float out = convolve(even_) + 0.5f * odd_[kHalf - 1];
    shiftIn(odd_, second);
    return out;
}

DistortionFx::DistortionFx() : Effect(kDistParams) {}

void DistortionFx::allocate(int /*maxBlock*/) {
    for (Channel& c : ch_) c.dry.allocate(Oversampler2x::kDelay + 1);
    drive_.prepare(sr_);
    tone_.prepare(sr_);
    mode_.prepare(sr_);
    mix_.prepare(sr_);
}

void DistortionFx::clear() {
    for (Channel& c : ch_) {
        c.os.reset();
        c.dry.clear();
        c.lowpass = c.dcIn = c.dcOut = 0.f;
    }
    drive_.reset();
    tone_.reset();
    mode_.reset();
    mix_.reset();
}

void DistortionFx::render(float* l, float* r, int n, const Context&) {
    mode_.set(choice(PMode));
    tone_.set(1.f - std::exp(-kTwoPi * param(PTone) / sr_));
    const float dc = 1.f - kTwoPi * 10.f / sr_;
    drive_.set(driveGain(param(PDrive)));
    mix_.set(param(PMix));
    float* io[2] = {l, r};
    float comp = 0.f, compFor = -1.f;  // costly, so worked out only when the drive moves
    for (int i = 0; i < n; ++i) {
        const float gain = drive_.next(), tone = tone_.next();
        const float mix = mix_.next();
        if (gain != compFor) comp = compensation(mode_.now, compFor = gain);
        const bool fading = mode_.fading();
        const float oldComp = fading ? compensation(mode_.before, gain) : 0.f;
        const float fade = fading ? mode_.next() : 1.f;
        const auto curve = [&](float v) {
            const float y = shape(v * gain, mode_.now) * comp;
            return fading ? lerp(shape(v * gain, mode_.before) * oldComp, y, fade) : y;
        };
        for (int c = 0; c < 2; ++c) {
            Channel& s = ch_[c];
            const float x = io[c][i];
            const auto two = s.os.up(x);
            const float wet = s.os.down(curve(two[0]), curve(two[1]));
            s.dcOut = wet - s.dcIn + dc * s.dcOut;  // fuzz is lopsided and would leave an offset
            s.dcIn = wet;
            s.lowpass += tone * (s.dcOut - s.lowpass);
            // Oversampling delays the wet path. Delaying the dry path too keeps the mix from hollowing out.
            s.dry.push(x);
            io[c][i] = lerp(s.dry.read(static_cast<float>(Oversampler2x::kDelay + 1)), s.lowpass, mix);
        }
    }
}

BitcrusherFx::BitcrusherFx() : Effect(kCrushParams) {}
void BitcrusherFx::allocate(int /*maxBlock*/) { mix_.prepare(sr_); }
void BitcrusherFx::clear() {
    holdL_ = holdR_ = 0.f;
    phase_ = 1.f;
    mix_.reset();
}

void BitcrusherFx::render(float* l, float* r, int n, const Context&) {
    // Above the engine's own rate there is nothing left to drop.
    const float step = std::min(1.f, param(PRate) / sr_);
    const float bits = param(PBits);
    mix_.set(param(PMix));
    for (int i = 0; i < n; ++i) {
        phase_ += step;
        if (phase_ >= 1.f) {
            phase_ -= std::floor(phase_);
            holdL_ = crushBits(l[i], bits);
            holdR_ = crushBits(r[i], bits);
        }
        const float mix = mix_.next();
        l[i] = lerp(l[i], holdL_, mix);
        r[i] = lerp(r[i], holdR_, mix);
    }
}

}  // namespace synth
