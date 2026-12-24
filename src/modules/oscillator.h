// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/module.h"
#include "core/smoother.h"

namespace synth {

/// @brief Return one sample of a band-limited waveform.
/// @param wave  0 sine, 1 saw, 2 square.
/// @param phase Position in the cycle, 0..1.
/// @param dt    Cycles per sample; sets how wide the corners are rounded.
float oscillatorSample(int wave, float phase, float dt);

class Oscillator final : public Module {
public:
    enum Wave { Sine = 0, Saw = 1, Square = 2 };
    enum Param { PWave, POctave, PFine, PCount };

    Oscillator();
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(AudioBlock& io, const Context& ctx) override;

    /// @brief Move to `midiNote`, taking `glideSec` seconds (0 jumps).
    void setNote(float midiNote, float glideSec = 0.f);
    /// The note being played or glided to, without bend, octave or fine tuning.
    float note() const { return note_; }
    void setBend(float semitones) { bend_ = semitones; }
    void setPitchModCents(const float* cents, int n) {
        pitchMod_ = cents;
        pitchModN_ = n;
    }

private:
    float sr_ = 48000.f;
    float note_ = 69.f;
    float pitch_ = 69.f;      // where the glide is now
    float glideStep_ = 0.f;   // semitones per sample
    float bend_ = 0.f;
    float phase_ = 0.f;
    ChoiceFade wave_{};
    Smoother tune_{};         // octave + fine + bend, in semitones
    const float* pitchMod_ = nullptr;
    int pitchModN_ = 0;
};

}  // namespace synth
