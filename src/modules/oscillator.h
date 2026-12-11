// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/module.h"
#include "core/smoother.h"

namespace synth {

class Oscillator final : public Module {
public:
    enum Wave { Sine = 0, Saw = 1, Square = 2 };
    enum Param { PWave, POctave, PFine, PCount };

    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(AudioBlock& io, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;

    void setNote(float midiNote);
    float note() const { return note_; }
    void setPitchModCents(const float* cents, int n) {
        pitchMod_ = cents;
        pitchModN_ = n;
    }

private:
    float sr_ = 48000.f;
    float note_ = 69.f;
    float wave_ = 0.f;
    float octave_ = 0.f;
    float fine_ = 0.f;
    float phase_ = 0.f;
    Smoother freq_{};
    const float* pitchMod_ = nullptr;
    int pitchModN_ = 0;
};

}  // namespace synth
