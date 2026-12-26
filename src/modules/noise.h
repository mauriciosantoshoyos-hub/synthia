// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/module.h"

#include <cstdint>

namespace synth {

class Noise final : public Module {
public:
    enum Color { White = 0, Pink = 1, Brown = 2 };
    enum Param { POn, PColor, PCount };

    Noise();
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(AudioBlock& io, const Context& ctx) override;

    /// @brief Give this instance its own random sequence, so that tracks don't play identical noise.
    void seed(uint32_t s) { rng_ = s; }

private:
    float white();
    uint32_t rng_ = 22222u;
    float b_[7]{};
    float brown_ = 0.f;
};

}  // namespace synth
