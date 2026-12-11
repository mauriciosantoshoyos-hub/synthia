// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/module.h"

namespace synth {

class Mixer final : public Module {
public:
    enum Param { POsc, PNoise, PCount };

    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(AudioBlock& io, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;

    void setNoise(const float* n, int frames) {
        noise_ = n;
        noiseN_ = frames;
    }

private:
    float oscLvl_ = 0.8f;
    float noiseLvl_ = 0.f;
    const float* noise_ = nullptr;
    int noiseN_ = 0;
};

}  // namespace synth
