// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/module.h"

#include <cstdint>

namespace synth {

class Noise final : public Module {
public:
    enum Color { White = 0, Pink = 1, Brown = 2 };
    enum Param { POn, PColor, PCount };

    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(AudioBlock& io, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;

private:
    float white();
    uint32_t rng_ = 22222u;
    float on_ = 0.f;
    float color_ = 0.f;
    float b0_ = 0, b1_ = 0, b2_ = 0, b3_ = 0, b4_ = 0, b5_ = 0, b6_ = 0;
    float brown_ = 0.f;
};

}  // namespace synth
