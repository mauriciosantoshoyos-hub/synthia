// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/module.h"
#include "core/smoother.h"

namespace synth {

class Amp final : public Module {
public:
    enum Param { PGain, PVelSens, PCount };

    Amp();
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(AudioBlock& io, const Context& ctx) override;

    /// @brief Set the note's velocity (0..1).
    /// @param atOnce True when the track is silent, so the new level needs no fade.
    void setVelocity(float v01, bool atOnce);
    void setEnv(const float* env, int n) {
        env_ = env;
        envN_ = n;
    }
    void setVolMod(const float* m, int n) {
        volMod_ = m;
        volModN_ = n;
    }

private:
    float velocity_ = 1.f;
    const float* env_ = nullptr;
    int envN_ = 0;
    const float* volMod_ = nullptr;
    int volModN_ = 0;
    Smoother gain_{};
};

}  // namespace synth
