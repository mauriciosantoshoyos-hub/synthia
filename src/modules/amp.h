// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/module.h"
#include "core/smoother.h"

namespace synth {

class Amp final : public Module {
public:
    enum Param { PGain, PVelSens, PCount };

    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(AudioBlock& io, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;

    void setVelocity(float v01);
    void setEnv(const float* env, int n);
    void setVolMod(const float* m, int n) {
        volMod_ = m;
        volModN_ = n;
    }

private:
    float gainDb_ = 0.f;
    float velSens_ = 0.5f;
    float velocity_ = 1.f;
    const float* env_ = nullptr;
    int envN_ = 0;
    const float* volMod_ = nullptr;
    int volModN_ = 0;
    Smoother gainLin_{};
};

}  // namespace synth
