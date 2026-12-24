// SPDX-License-Identifier: GPL-3.0-or-later
#include "fx/compressor.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace synth {
namespace {
const std::array<ParamInfo, CompressorFx::PCount> kCompParams{{
    {"comp.on", "On", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"comp.th", "Thresh", -60, 0, -18, "dB"},
    {"comp.ratio", "Ratio", 1, 20, 4, ":1", ParamCurve::Log},
    {"comp.atk", "Attack", 0.0001f, 0.1f, 0.01f, "s", ParamCurve::Log},
    {"comp.rel", "Release", 0.01f, 1, 0.12f, "s", ParamCurve::Log},
    {"comp.knee", "Knee", 0, 12, 6, "dB"},
    {"comp.makeup", "Makeup", 0, 24, 0, "dB"},
}};
const std::array<ParamInfo, EqFx::PCount> kEqParams{{
    {"eq.on", "On", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"eq.lof", "Low freq", 20, 500, 120, "Hz", ParamCurve::Log},
    {"eq.log", "Low gain", -12, 12, 0, "dB"},
    {"eq.midf", "Mid freq", 100, 10000, 1200, "Hz", ParamCurve::Log},
    {"eq.midg", "Mid gain", -12, 12, 0, "dB"},
    {"eq.midq", "Mid Q", 0.3f, 10, 1.4f, "", ParamCurve::Log},
    {"eq.hif", "High freq", 1000, 20000, 8000, "Hz", ParamCurve::Log},
    {"eq.hig", "High gain", -12, 12, 0, "dB"},
}};

Biquad normalized(float b0, float b1, float b2, float a0, float a1, float a2) {
    return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
}

Biquad blend(const Biquad& a, const Biquad& b, float t) {
    return {lerp(a.b0, b.b0, t), lerp(a.b1, b.b1, t), lerp(a.b2, b.b2, t), lerp(a.a1, b.a1, t), lerp(a.a2, b.a2, t)};
}

struct Corner {
    float A, c, s;
};
Corner corner(float hz, float db, float sr) {
    const float w = kTwoPi * std::min(hz, sr * 0.49f) / sr;
    return {std::pow(10.f, db / 40.f), std::cos(w), std::sin(w)};
}

Biquad lowShelf(float hz, float db, float sr) {
    const auto [A, c, s] = corner(hz, db, sr);
    const float beta = std::sqrt(2.f * A) * s;
    return normalized(A * ((A + 1) - (A - 1) * c + beta), 2 * A * ((A - 1) - (A + 1) * c),
                      A * ((A + 1) - (A - 1) * c - beta), (A + 1) + (A - 1) * c + beta,
                      -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - beta);
}
Biquad highShelf(float hz, float db, float sr) {
    const auto [A, c, s] = corner(hz, db, sr);
    const float beta = std::sqrt(2.f * A) * s;
    return normalized(A * ((A + 1) + (A - 1) * c + beta), -2 * A * ((A - 1) + (A + 1) * c),
                      A * ((A + 1) + (A - 1) * c - beta), (A + 1) - (A - 1) * c + beta,
                      2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - beta);
}
Biquad peak(float hz, float db, float q, float sr) {
    const auto [A, c, s] = corner(hz, db, sr);
    const float alpha = s / (2.f * q);
    return normalized(1 + alpha * A, -2 * c, 1 - alpha * A, 1 + alpha / A, -2 * c, 1 - alpha / A);
}
}  // namespace

float compressorGainDb(float levelDb, float threshold, float ratio, float knee) {
    const float over = levelDb - threshold;
    const float slope = 1.f / ratio - 1.f;
    if (2.f * over <= -knee) return 0.f;
    if (2.f * over >= knee) return slope * over;
    const float into = over + 0.5f * knee;
    return slope * into * into / (2.f * knee);
}

CompressorFx::CompressorFx() : Effect(kCompParams) {}
void CompressorFx::allocate(int /*maxBlock*/) {
    for (Smoother* s : {&makeup_, &threshold_, &ratio_, &knee_}) s->prepare(sr_);
}
void CompressorFx::clear() {
    env_ = 0.f;
    for (Smoother* s : {&makeup_, &threshold_, &ratio_, &knee_}) s->reset();
}

void CompressorFx::render(float* l, float* r, int n, const Context&) {
    const float attack = 1.f - std::exp(-1.f / (param(PAttack) * sr_));
    const float release = 1.f - std::exp(-1.f / (param(PRelease) * sr_));
    threshold_.set(param(PThresh));
    ratio_.set(param(PRatio));
    knee_.set(param(PKnee));
    makeup_.set(dbToLin(param(PMakeup)));
    for (int i = 0; i < n; ++i) {
        const float in = std::max(std::fabs(l[i]), std::fabs(r[i]));
        env_ += (in > env_ ? attack : release) * (in - env_);
        const float threshold = threshold_.next(), ratio = ratio_.next(), knee = knee_.next();
        const float g = makeup_.next() * dbToLin(compressorGainDb(linToDb(env_), threshold, ratio, knee));
        l[i] *= g;
        r[i] *= g;
    }
}

EqBands designEq(const EqSettings& s, float sr) {
    return {lowShelf(s.lowHz, s.lowDb, sr), peak(s.midHz, s.midDb, s.midQ, sr), highShelf(s.highHz, s.highDb, sr)};
}

float eqGainDb(const EqBands& bands, float hz, float sr) {
    const std::complex<float> z = std::polar(1.f, -kTwoPi * hz / sr);
    float db = 0.f;
    for (const Biquad& b : bands)
        db += linToDb(std::abs((b.b0 + z * (b.b1 + z * b.b2)) / (1.f + z * (b.a1 + z * b.a2))));
    return db;
}

EqFx::EqFx() : Effect(kEqParams) {}

EqSettings EqFx::settings() const {
    return {param(PLoF), param(PLoG), param(PMidF), param(PMidG), param(PMidQ), param(PHiF), param(PHiG)};
}

void EqFx::allocate(int /*maxBlock*/) {
    for (Smoother& k : knobs_) k.prepare(sr_ / 32.f, 15.f);  // stepped once per 32 samples
}
void EqFx::clear() {
    for (Smoother& k : knobs_) k.reset();
    for (auto& channel : state_)
        for (State& s : channel) s = State{};
}

void EqFx::render(float* l, float* r, int n, const Context&) {
    bool fresh = false;
    for (int k = 0; k < 7; ++k) {
        Smoother& s = knobs_[static_cast<std::size_t>(k)];
        fresh = fresh || !s.primed;
        s.set(param(k + 1));
    }
    float* io[2] = {l, r};
    for (int start = 0; start < n; start += 32) {
        const bool moving = std::any_of(knobs_.begin(), knobs_.end(), [](const Smoother& k) { return !k.settled(); });
        const EqBands from = bands_;
        if (moving || fresh) {
            bands_ = designEq({knobs_[0].next(), knobs_[1].next(), knobs_[2].next(), knobs_[3].next(),
                               knobs_[4].next(), knobs_[5].next(), knobs_[6].next()},
                              sr_);
        }
        const bool glide = moving && !fresh;
        fresh = false;
        const int end = std::min(n, start + 32);
        const float share = 1.f / static_cast<float>(end - start);
        for (int c = 0; c < 2; ++c) {
            for (int b = 0; b < 3; ++b) {
                const Biquad to = bands_[static_cast<std::size_t>(b)];
                const Biquad old = from[static_cast<std::size_t>(b)];
                Biquad q = to;
                State s = state_[c][b];
                for (int i = start; i < end; ++i) {
                    const float x = io[c][i];
                    // Between two stable filters every point in between is stable too.
                    if (glide) q = blend(old, to, share * static_cast<float>(i + 1 - start));
                    const float y = q.b0 * x + s.z1;
                    s.z1 = q.b1 * x - q.a1 * y + s.z2;
                    s.z2 = q.b2 * x - q.a2 * y;
                    io[c][i] = y;
                }
                state_[c][b] = s;
            }
        }
    }
}

}  // namespace synth
