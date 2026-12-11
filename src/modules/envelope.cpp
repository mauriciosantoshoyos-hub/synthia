// SPDX-License-Identifier: GPL-3.0-or-later
#include "envelope.h"

#include "core/dsp.h"

#include <cmath>

namespace synth {

namespace {
const ParamInfo kEnvParams[] = {
    {"env.attack", "Attack", 0.001f, 5.f, 0.012f, "s", ParamCurve::Log, true},
    {"env.decay", "Decay", 0.001f, 5.f, 0.24f, "s", ParamCurve::Log, true},
    {"env.sustain", "Sustain", 0.f, 1.f, 0.7f, "%", ParamCurve::Linear, true},
    {"env.release", "Release", 0.001f, 10.f, 0.8f, "s", ParamCurve::Log, true},
};

float poleToward(float timeSec, float sr) {
    timeSec = std::max(timeSec, 0.0005f);
    // ~95% of the way in `timeSec`.
    return 1.f - std::exp(-3.f / (timeSec * sr));
}
}  // namespace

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
    const float a = poleToward(attack_, sr_);
    const float d = poleToward(decay_, sr_);
    const float r = poleToward(release_, sr_);
    const float sus = clampf(sustain_, 0.f, 1.f);
    // Slightly convex attack: approach an overshoot target and clip at 1.
    const float attackTarget = 1.2f;

    for (int i = 0; i < io.numFrames; ++i) {
        switch (stage_) {
            case Stage::Attack:
                level_ += (attackTarget - level_) * a;
                if (level_ >= 1.f) {
                    level_ = 1.f;
                    stage_ = Stage::Decay;
                }
                break;
            case Stage::Decay:
                level_ += (sus - level_) * d;
                if (std::fabs(level_ - sus) < 1.0e-4f || (sus < level_ && level_ <= sus + 1.0e-4f) ||
                    (level_ <= sus)) {
                    level_ = sus;
                    stage_ = Stage::Sustain;
                }
                break;
            case Stage::Sustain:
                level_ = sus;
                break;
            case Stage::Release:
                level_ += (0.f - level_) * r;
                if (level_ < 1.0e-5f) {
                    level_ = 0.f;
                    stage_ = Stage::Idle;
                }
                break;
            case Stage::Idle:
            default:
                level_ = 0.f;
                break;
        }
        out[i] = level_;
    }
}

const ParamInfo* Envelope::paramTable(int& count) const {
    count = PCount;
    return kEnvParams;
}

void Envelope::setParam(int index, float value) {
    switch (index) {
        case PAttack:
            attack_ = clampf(value, 0.001f, 5.f);
            break;
        case PDecay:
            decay_ = clampf(value, 0.001f, 5.f);
            break;
        case PSustain:
            sustain_ = clampf(value, 0.f, 1.f);
            break;
        case PRelease:
            release_ = clampf(value, 0.001f, 10.f);
            break;
        default:
            break;
    }
}

float Envelope::param(int index) const {
    switch (index) {
        case PAttack:
            return attack_;
        case PDecay:
            return decay_;
        case PSustain:
            return sustain_;
        case PRelease:
            return release_;
        default:
            return 0.f;
    }
}

}  // namespace synth
