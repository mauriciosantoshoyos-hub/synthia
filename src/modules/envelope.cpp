// SPDX-License-Identifier: GPL-3.0-or-later
#include "modules/envelope.h"

#include <cmath>

namespace synth {
namespace {
const std::array<ParamInfo, Envelope::PCount> kParams{{
    {"env.attack", "Attack", 0.001f, 5, 0.012f, "s", ParamCurve::Log},
    {"env.decay", "Decay", 0.001f, 5, 0.24f, "s", ParamCurve::Log},
    {"env.sustain", "Sustain", 0, 1, 0.7f, "%"},
    {"env.release", "Release", 0.001f, 10, 0.8f, "s", ParamCurve::Log},
}};

// The attack heads for 1.2 and stops at 1, which gives the slightly convex rise of an analog envelope.
constexpr float kAttackTarget = 1.2f;
constexpr float kAttackShape = 1.791759f;  // ln 6: reaches 1 exactly when the attack time is up
constexpr float kFallShape = 3.f;          // decay and release are 95% done in their time
constexpr float kSilence = 1.0e-4f;        // -80 dB

float approach(float shape, float seconds, float sr) { return 1.f - std::exp(-shape / (seconds * sr)); }
}  // namespace

float envelopeLevel(float t, float heldFor, float attack, float decay, float sustain, float release) {
    const auto whileHeld = [&](float u) {
        if (u < attack) return kAttackTarget * (1.f - std::exp(-kAttackShape * u / attack));
        return sustain + (1.f - sustain) * std::exp(-kFallShape * (u - attack) / decay);
    };
    if (t <= heldFor) return whileHeld(t);
    return whileHeld(heldFor) * std::exp(-kFallShape * (t - heldFor) / release);
}

Envelope::Envelope() : Module(kParams) {}

void Envelope::prepare(float sampleRate, int /*maxBlock*/) {
    sr_ = sampleRate;
    reset();
}

void Envelope::reset() {
    stage_ = Stage::Idle;
    level_ = 0.f;
}

void Envelope::noteOn() { stage_ = Stage::Attack; }

void Envelope::noteOff() {
    if (stage_ != Stage::Idle) stage_ = Stage::Release;
}

void Envelope::process(AudioBlock& io, const Context& /*ctx*/) {
    float* out = io.mono();
    if (!out) return;
    const float attack = approach(kAttackShape, param(PAttack), sr_);
    const float decay = approach(kFallShape, param(PDecay), sr_);
    const float release = approach(kFallShape, param(PRelease), sr_);
    const float follow = approach(1.f, 0.005f, sr_);  // the Sustain knob moves a held note smoothly
    const float sustain = param(PSustain);

    for (int i = 0; i < io.numFrames; ++i) {
        switch (stage_) {
            case Stage::Attack:
                level_ += (kAttackTarget - level_) * attack;
                if (level_ >= 1.f) {
                    level_ = 1.f;
                    stage_ = Stage::Decay;
                }
                break;
            case Stage::Decay:
                level_ += (sustain - level_) * decay;
                if (std::fabs(level_ - sustain) < kSilence) stage_ = Stage::Sustain;
                break;
            case Stage::Sustain:
                level_ += (sustain - level_) * follow;
                break;
            case Stage::Release:
                level_ -= level_ * release;
                if (level_ < kSilence) reset();
                break;
            case Stage::Idle:
                break;
        }
        out[i] = level_;
    }
}

}  // namespace synth
