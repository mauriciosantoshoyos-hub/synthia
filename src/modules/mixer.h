// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/module.h"
#include "core/smoother.h"

namespace synth {

class Mixer final : public Module {
public:
    enum Param { POsc, PNoise, PCount };

    Mixer();
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(AudioBlock& io, const Context& ctx) override;

    void setNoise(const float* n, int frames) {
        noise_ = n;
        noiseN_ = frames;
    }

private:
    Smoother osc_{}, noiseLevel_{};
    const float* noise_ = nullptr;
    int noiseN_ = 0;
};

}  // namespace synth
