// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/module.h"

namespace synth {

class Envelope final : public Module {
public:
    enum Param { PAttack, PDecay, PSustain, PRelease, PCount };
    enum class Stage { Idle, Attack, Decay, Sustain, Release };

    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(AudioBlock& io, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;

    void noteOn();
    void noteOff();
    bool active() const { return stage_ != Stage::Idle; }
    Stage stage() const { return stage_; }
    float level() const { return level_; }

private:
    float sr_ = 48000.f;
    float attack_ = 0.012f;
    float decay_ = 0.24f;
    float sustain_ = 0.7f;
    float release_ = 0.8f;
    float level_ = 0.f;
    Stage stage_ = Stage::Idle;
};

}  // namespace synth
