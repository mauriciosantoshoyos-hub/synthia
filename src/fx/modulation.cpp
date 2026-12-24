// SPDX-License-Identifier: GPL-3.0-or-later
#include "fx/modulation.h"

#include "notes/rates.h"

#include <algorithm>
#include <cmath>

namespace synth {
namespace {
constexpr const char* kStages[] = {"4 stage", "8 stage", "12 stage"};
constexpr const char* kShapes[] = {"Sine", "Square"};
const std::array<ParamInfo, ChorusFx::PCount> kChorusParams{{
    {"ch.on", "On", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"ch.rate", "Rate", 0.1f, 5, 0.8f, "Hz", ParamCurve::Log},
    {"ch.depth", "Depth", 0, 1, 0.45f, "%"},
    {"ch.mix", "Mix", 0, 1, 0.35f, "%"},
}};
const std::array<ParamInfo, FlangerFx::PCount> kFlangerParams{{
    {"fl.on", "On", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"fl.rate", "Rate", 0.05f, 5, 0.2f, "Hz", ParamCurve::Log},
    {"fl.depth", "Depth", 0, 1, 0.4f, "%"},
    {"fl.fb", "Feedback", -0.95f, 0.95f, 0.3f, "%"},
    {"fl.mix", "Mix", 0, 1, 0.5f, "%"},
}};
const std::array<ParamInfo, PhaserFx::PCount> kPhaserParams{{
    {"ph.on", "On", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"ph.st", "Stages", 4, 12, 4, "", ParamCurve::Linear, false, 4, kStages, 3},
    {"ph.rate", "Rate", 0.05f, 5, 0.4f, "Hz", ParamCurve::Log},
    {"ph.depth", "Depth", 0, 1, 0.5f, "%"},
    {"ph.fb", "Feedback", 0, 0.95f, 0.3f, "%"},
    {"ph.mix", "Mix", 0, 1, 0.5f, "%"},
}};
const std::array<ParamInfo, TremoloFx::PCount> kTremoloParams{{
    {"tr.on", "On", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"tr.shape", "Shape", 0, 1, 0, "", ParamCurve::Linear, false, 1, kShapes, 2},
    {"tr.rate", "Rate", 1, 20, 4, "Hz", ParamCurve::Log},
    {"tr.depth", "Depth", 0, 1, 0.5f, "%"},
    {"tr.sync", "Sync", 0, kSyncCount - 1, 0, "", ParamCurve::Linear, false, 1, kSyncNames, kSyncCount},
}};

/// The left and right sweeps run a quarter cycle apart, which widens the sound.
float sweep(float phase, int channel) { return std::sin(kTwoPi * (phase + (channel ? 0.25f : 0.f))); }
}  // namespace

ChorusFx::ChorusFx() : Effect(kChorusParams) {}
void ChorusFx::allocate(int /*maxBlock*/) {
    for (DelayLine& d : line_) d.allocate(static_cast<int>(sr_ * 0.026f) + 2);
    depth_.prepare(sr_, 20.f);
    mix_.prepare(sr_);
}
void ChorusFx::clear() {
    for (DelayLine& d : line_) d.clear();
    depth_.reset();
    mix_.reset();
}
void ChorusFx::render(float* l, float* r, int n, const Context&) {
    const float center = 0.015f * sr_;
    const float dt = param(PRate) / sr_;
    depth_.set(param(PDepth) * 0.010f * sr_);
    mix_.set(param(PMix));
    float* io[2] = {l, r};
    for (int i = 0; i < n; ++i) {
        const float depth = depth_.next(), mix = mix_.next();
        for (int c = 0; c < 2; ++c) {
            line_[c].push(io[c][i]);
            io[c][i] = lerp(io[c][i], line_[c].readHeld(center + depth * sweep(phase_, c)), mix);
        }
        phase_ = wrap01(phase_ + dt);
    }
}

FlangerFx::FlangerFx() : Effect(kFlangerParams) {}
void FlangerFx::allocate(int /*maxBlock*/) {
    for (DelayLine& d : line_) d.allocate(static_cast<int>(sr_ * 0.006f) + 4);
    depth_.prepare(sr_, 20.f);
    feedback_.prepare(sr_);
    mix_.prepare(sr_);
}
void FlangerFx::clear() {
    for (DelayLine& d : line_) d.clear();
    depth_.reset();
    feedback_.reset();
    mix_.reset();
}
void FlangerFx::render(float* l, float* r, int n, const Context&) {
    const float dt = param(PRate) / sr_;
    depth_.set(param(PDepth) * 0.005f * sr_);
    feedback_.set(param(PFb));
    mix_.set(param(PMix));
    float* io[2] = {l, r};
    for (int i = 0; i < n; ++i) {
        const float depth = depth_.next(), fb = feedback_.next(), mix = mix_.next();
        for (int c = 0; c < 2; ++c) {
            const float wet = line_[c].readHeld(2.f + depth * (0.5f + 0.5f * sweep(phase_, c)));
            line_[c].push(io[c][i] + wet * fb);
            io[c][i] = lerp(io[c][i], wet, mix);
        }
        phase_ = wrap01(phase_ + dt);
    }
}

PhaserFx::PhaserFx() : Effect(kPhaserParams) {}
void PhaserFx::allocate(int /*maxBlock*/) {
    depth_.prepare(sr_, 20.f);
    feedback_.prepare(sr_);
    mix_.prepare(sr_);
    stages_.prepare(sr_);
}
void PhaserFx::clear() {
    for (Channel& c : ch_) c = Channel{};
    depth_.reset();
    feedback_.reset();
    mix_.reset();
    stages_.reset();
}
void PhaserFx::render(float* l, float* r, int n, const Context&) {
    const bool wasFading = stages_.fading();
    stages_.set(choice(PStages));
    if (!wasFading && stages_.fading() && stages_.now > stages_.before) {
        // Stages that join in start empty. What they last held belongs to another moment.
        for (Channel& s : ch_) std::fill(s.z + stages_.before, s.z + stages_.now, 0.f);
    }
    const float dt = param(PRate) / sr_;
    depth_.set(param(PDepth));
    feedback_.set(param(PFb));
    mix_.set(param(PMix));
    float* io[2] = {l, r};
    for (int i = 0; i < n; ++i) {
        const float depth = depth_.next(), fb = feedback_.next(), mix = mix_.next();
        const bool fading = stages_.fading();
        const float fade = fading ? stages_.next() : 1.f;
        const int stages = fading ? std::max(stages_.before, stages_.now) : stages_.now;
        for (int c = 0; c < 2; ++c) {
            Channel& s = ch_[c];
            // The notches sweep three octaves up from 200 Hz.
            const float hz = 200.f * std::exp2(3.f * depth * (0.5f + 0.5f * sweep(phase_, c)));
            const float w = std::tan(0.5f * kTwoPi * hz / sr_);
            const float a = (w - 1.f) / (w + 1.f);
            // Each stage passes every frequency at gain 1, so feedback below 1 can't run away.
            float x = io[c][i] + s.last * fb;
            float tap[2] = {};  // the sound after the old and the new number of stages
            for (int k = 0; k < stages; ++k) {
                const float y = a * x + s.z[k];
                s.z[k] = x - a * y;
                x = y;
                if (k + 1 == stages_.before) tap[0] = x;
                if (k + 1 == stages_.now) tap[1] = x;
            }
            x = fading ? lerp(tap[0], tap[1], fade) : tap[1];
            s.last = x;
            io[c][i] = lerp(io[c][i], x, mix);
        }
        phase_ = wrap01(phase_ + dt);
    }
}

float tremoloGain(int shape, float phase, float depth) {
    const float open = shape == 0 ? 0.5f + 0.5f * std::sin(kTwoPi * phase) : (phase < 0.5f ? 1.f : 0.f);
    return 1.f - depth + depth * open;
}

TremoloFx::TremoloFx() : Effect(kTremoloParams) {}
void TremoloFx::allocate(int /*maxBlock*/) { gain_.prepare(sr_, 1.f); }
void TremoloFx::clear() {
    phase_ = 0.f;
    gain_.reset();
}
void TremoloFx::render(float* l, float* r, int n, const Context& ctx) {
    const int shape = choice(PShape);
    const float depth = param(PDepth);
    const double beats = kSyncBeats[choice(PSync)];
    const float hz = beats > 0.0 ? static_cast<float>(ctx.bpm / (60.0 * beats)) : param(PRate);
    // A synced tremolo pulses on the beat, not just at its speed.
    if (beats > 0.0) phase_ = static_cast<float>(ctx.beatStart / beats - std::floor(ctx.beatStart / beats));
    for (int i = 0; i < n; ++i) {
        gain_.set(tremoloGain(shape, phase_, depth));  // 1 ms of slope takes the click out of a square
        const float g = gain_.next();
        l[i] *= g;
        r[i] *= g;
        phase_ = wrap01(phase_ + hz / sr_);
    }
}

}  // namespace synth
