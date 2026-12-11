// SPDX-License-Identifier: GPL-3.0-or-later
#include "oscillator.h"

#include "core/dsp.h"

#include <cmath>

namespace synth {

namespace {
const ParamInfo kOscParams[] = {
    {"osc.wave", "Wave", 0.f, 2.f, 0.f, "", ParamCurve::Linear, false},
    {"osc.octave", "Octave", -2.f, 2.f, 0.f, "", ParamCurve::Linear, true},
    {"osc.fine", "Fine", -100.f, 100.f, 0.f, "ct", ParamCurve::Linear, true},
};
}  // namespace

void Oscillator::prepare(float sampleRate, int /*maxBlock*/) {
    sr_ = sampleRate;
    freq_.prepare(sampleRate, 5.f);
    reset();
}

void Oscillator::reset() {
    phase_ = 0.f;
    const float hz = clampf(midiToHz(note_ + octave_ * 12.f + fine_ * 0.01f), 20.f, 20000.f);
    freq_.snap(hz);
}

void Oscillator::setNote(float midiNote) { note_ = midiNote; }

void Oscillator::process(AudioBlock& io, const Context& /*ctx*/) {
    float* out = io.mono();
    if (!out) return;
    const int wave = static_cast<int>(std::lround(clampf(wave_, 0.f, 2.f)));
    const float twoPi = 6.283185307179586f;

    for (int i = 0; i < io.numFrames; ++i) {
        const float cents = (pitchMod_ && i < pitchModN_) ? pitchMod_[i] : 0.f;
        const float targetHz =
            clampf(midiToHz(note_ + octave_ * 12.f + fine_ * 0.01f + cents * 0.01f), 20.f, 20000.f);
        freq_.set(targetHz);
        const float hz = freq_.next();
        const float dt = hz * (sr_ > 0.f ? 1.f / sr_ : 0.f);
        float t = phase_;
        float s = 0.f;
        if (wave == Sine) {
            s = std::sin(twoPi * t);
        } else if (wave == Saw) {
            s = (2.f * t - 1.f) - polyblep(t, dt);
        } else {
            s = (t < 0.5f ? 1.f : -1.f) + polyblep(t, dt) - polyblep(wrap01(t + 0.5f), dt);
        }
        out[i] = s;
        phase_ = wrap01(phase_ + dt);
    }
}

const ParamInfo* Oscillator::paramTable(int& count) const {
    count = PCount;
    return kOscParams;
}

void Oscillator::setParam(int index, float value) {
    switch (index) {
        case PWave:
            wave_ = clampf(value, 0.f, 2.f);
            break;
        case POctave:
            octave_ = clampf(value, -2.f, 2.f);
            break;
        case PFine:
            fine_ = clampf(value, -100.f, 100.f);
            break;
        default:
            break;
    }
}

float Oscillator::param(int index) const {
    switch (index) {
        case PWave:
            return wave_;
        case POctave:
            return octave_;
        case PFine:
            return fine_;
        default:
            return 0.f;
    }
}

}  // namespace synth
