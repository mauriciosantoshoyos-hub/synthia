// SPDX-License-Identifier: GPL-3.0-or-later
#include "modules/amp.h"

namespace synth {
namespace {
const std::array<ParamInfo, Amp::PCount> kParams{{
    {"amp.gain", "Gain", -24, 12, 0, "dB", ParamCurve::Db},
    {"amp.velsens", "Vel. sens", 0, 1, 0.5f, "%"},
}};
}  // namespace

Amp::Amp() : Module(kParams) {}

void Amp::prepare(float sampleRate, int /*maxBlock*/) {
    gain_.prepare(sampleRate);
    reset();
}

void Amp::reset() {
    gain_.reset();
    env_ = volMod_ = nullptr;
    envN_ = volModN_ = 0;
}

void Amp::setVelocity(float v01, bool atOnce) {
    velocity_ = clampf(v01, 0.f, 1.f);
    if (atOnce) gain_.reset();
}

void Amp::process(AudioBlock& io, const Context& /*ctx*/) {
    float* x = io.mono();
    if (!x) return;
    const float sens = param(PVelSens);
    gain_.set(dbToLin(param(PGain)) * (1.f - sens + sens * velocity_));
    for (int i = 0; i < io.numFrames; ++i) {
        const float e = (env_ && i < envN_) ? env_[i] : 1.f;
        const float m = (volMod_ && i < volModN_) ? volMod_[i] : 1.f;
        x[i] *= gain_.next() * e * m;
    }
}

}  // namespace synth
