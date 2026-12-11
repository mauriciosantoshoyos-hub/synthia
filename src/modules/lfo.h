// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/module.h"

namespace synth {

class Lfo final : public Module {
public:
    enum Wave { Sine = 0, Tri = 1, Square = 2 };
    enum Param { POn, PWave, PRate, PDepth, PVolDepth, PCount };

    explicit Lfo(float depthMin, float depthMax, float depthDef, const char* depthUnit);

    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(AudioBlock& io, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;

private:
    ParamInfo table_[PCount]{};
    float sr_ = 48000.f;
    float on_ = 0.f;
    float wave_ = 0.f;
    float rate_ = 5.f;
    float depth_ = 10.f;
    float volDepth_ = 0.f;
    float depthMin_ = 0.f;
    float depthMax_ = 1200.f;
    float phase_ = 0.f;
};

}  // namespace synth
