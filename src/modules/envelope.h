// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/module.h"

namespace synth {

/// @brief Return an ADSR level `t` seconds after the key goes down, for the panel's graph.
/// @param heldFor How long the key stays down, in seconds.
float envelopeLevel(float t, float heldFor, float attack, float decay, float sustain, float release);

class Envelope final : public Module {
public:
    enum Param { PAttack, PDecay, PSustain, PRelease, PCount };
    enum class Stage { Idle, Attack, Decay, Sustain, Release };

    Envelope();
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(AudioBlock& io, const Context& ctx) override;

    void noteOn();
    void noteOff();
    bool active() const { return stage_ != Stage::Idle; }
    Stage stage() const { return stage_; }
    float level() const { return level_; }

private:
    float sr_ = 48000.f;
    float level_ = 0.f;
    Stage stage_ = Stage::Idle;
};

}  // namespace synth
