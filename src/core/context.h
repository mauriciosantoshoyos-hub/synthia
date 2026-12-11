// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace synth {

struct Context {
    float sampleRate = 48000.f;
    float invSampleRate = 1.f / 48000.f;
    int blockSize = 256;
    float bpm = 120.f;
    bool playing = true;
    int ticks32 = 0;
    double sampleTime = 0.0;  // samples since start

    void setSampleRate(float sr) {
        sampleRate = sr;
        invSampleRate = (sr > 0.f) ? 1.f / sr : 0.f;
    }
};

}  // namespace synth
