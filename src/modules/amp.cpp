// SPDX-License-Identifier: GPL-3.0-or-later
#include "amp.h"

#include "core/dsp.h"

namespace synth {

namespace {
const ParamInfo kAmpParams[] = {
    {"amp.gain", "Gain", -24.f, 12.f, 0.f, "dB", ParamCurve::Db, true},
    {"amp.velsens", "Vel. sens", 0.f, 1.f, 0.5f, "%", ParamCurve::Linear, true},
};
}  // namespace

void Amp::prepare(float sampleRate, int /*maxBlock*/) {
    gainLin_.prepare(sampleRate, 5.f);
    reset();
}

void Amp::reset() {
    gainLin_.snap(dbToLin(gainDb_));
    env_ = nullptr;
    envN_ = 0;
}

void Amp::setVelocity(float v01) { velocity_ = clampf(v01, 0.f, 1.f); }

void Amp::setEnv(const float* env, int n) {
    env_ = env;
    envN_ = n;
}

void Amp::process(AudioBlock& io, const Context& /*ctx*/) {
    float* x = io.mono();
    if (!x) return;
    gainLin_.set(dbToLin(gainDb_));
    const float velScale = 1.f - velSens_ + velSens_ * velocity_;
    for (int i = 0; i < io.numFrames; ++i) {
        const float g = gainLin_.next() * velScale;
        const float e = (env_ && i < envN_) ? env_[i] : 1.f;
        const float vm = (volMod_ && i < volModN_) ? volMod_[i] : 1.f;
        x[i] *= g * e * vm;
    }
}

const ParamInfo* Amp::paramTable(int& count) const {
    count = PCount;
    return kAmpParams;
}

void Amp::setParam(int index, float value) {
    switch (index) {
        case PGain:
            gainDb_ = clampf(value, -24.f, 12.f);
            break;
        case PVelSens:
            velSens_ = clampf(value, 0.f, 1.f);
            break;
        default:
            break;
    }
}

float Amp::param(int index) const {
    switch (index) {
        case PGain:
            return gainDb_;
        case PVelSens:
            return velSens_;
        default:
            return 0.f;
    }
}

}  // namespace synth
