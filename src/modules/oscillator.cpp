// SPDX-License-Identifier: GPL-3.0-or-later
#include "modules/oscillator.h"

#include <cmath>

namespace synth {
namespace {
constexpr const char* kWaves[] = {"Sine", "Saw", "Square"};
const std::array<ParamInfo, Oscillator::PCount> kParams{{
    {"osc.wave", "Wave", 0, 2, 0, "", ParamCurve::Linear, false, 1, kWaves, 3},
    {"osc.octave", "Octave", -2, 2, 0, "", ParamCurve::Linear, true, 1},
    {"osc.fine", "Fine", -100, 100, 0, "ct"},
}};
}  // namespace

float oscillatorSample(int wave, float t, float dt) {
    if (wave == Oscillator::Sine) return std::sin(kTwoPi * t);
    if (wave == Oscillator::Saw) return (2.f * t - 1.f) - polyblep(t, dt);
    return (t < 0.5f ? 1.f : -1.f) + polyblep(t, dt) - polyblep(wrap01(t + 0.5f), dt);
}

Oscillator::Oscillator() : Module(kParams) {}

void Oscillator::prepare(float sampleRate, int /*maxBlock*/) {
    sr_ = sampleRate;
    tune_.prepare(sampleRate);
    wave_.prepare(sampleRate);
    reset();
}

void Oscillator::reset() {
    phase_ = 0.f;
    pitch_ = note_;
    glideStep_ = 0.f;
    bend_ = 0.f;
    tune_.reset();
    wave_.reset();
    pitchMod_ = nullptr;
    pitchModN_ = 0;
}

void Oscillator::setNote(float midiNote, float glideSec) {
    note_ = midiNote;
    const float samples = glideSec * sr_;
    if (samples < 1.f) pitch_ = midiNote;
    glideStep_ = samples < 1.f ? 0.f : (midiNote - pitch_) / samples;
}

void Oscillator::process(AudioBlock& io, const Context& /*ctx*/) {
    float* out = io.mono();
    if (!out) return;
    wave_.set(choice(PWave));
    tune_.set(param(POctave) * 12.f + param(PFine) * 0.01f + bend_);

    float lastSemis = 1.0e9f;
    float dt = 0.f;
    for (int i = 0; i < io.numFrames; ++i) {
        if (glideStep_ != 0.f) {
            pitch_ += glideStep_;
            if ((glideStep_ > 0.f) == (pitch_ >= note_)) {
                pitch_ = note_;
                glideStep_ = 0.f;
            }
        }
        const float cents = (pitchMod_ && i < pitchModN_) ? pitchMod_[i] : 0.f;
        const float semis = pitch_ + tune_.next() + cents * 0.01f;
        if (semis != lastSemis) {  // skip the costly exp while the pitch holds still
            lastSemis = semis;
            dt = clampf(midiToHz(semis), 20.f, std::min(20000.f, sr_ * 0.45f)) / sr_;
        }
        out[i] = oscillatorSample(wave_.now, phase_, dt);
        if (wave_.fading()) out[i] = lerp(oscillatorSample(wave_.before, phase_, dt), out[i], wave_.next());
        phase_ = wrap01(phase_ + dt);
    }
}

}  // namespace synth
