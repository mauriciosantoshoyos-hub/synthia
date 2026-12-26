// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/module.h"

namespace synth {

/// @brief Return a slow wave's value, -1..1.
/// @param wave  0 sine, 1 triangle, 2 square.
/// @param phase Position in the cycle, 0..1.
float lfoValue(int wave, float phase);

/// @brief A free-running low-frequency oscillator. It writes -1..1; the track applies the depths.
class Lfo final : public Module {
public:
    enum Wave { Sine = 0, Tri = 1, Square = 2 };
    /// PVolDepth exists only when the target is CutoffAndVolume.
    enum Param { POn, PWave, PRate, PDepth, PVolDepth, PCount };
    enum class Target { Pitch, CutoffAndVolume };

    explicit Lfo(Target target);
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(AudioBlock& io, const Context& ctx) override;
    bool on() const { return flag(POn); }

private:
    float sr_ = 48000.f;
    float phase_ = 0.f;
};

}  // namespace synth
