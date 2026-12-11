// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "dsp.h"
#include <cmath>

namespace synth {

// One-pole smoother (~5 ms) so knob moves don't click.
struct Smoother {
    float current = 0.f;
    float target = 0.f;
    float coeff = 0.f;

    void prepare(float sampleRate, float timeMs = 5.f) {
        float t = std::max(0.001f, timeMs) * 0.001f;
        coeff = std::exp(-1.f / (t * sampleRate));
    }

    void snap(float v) { current = target = v; }
    void set(float v) { target = v; }

    float next() {
        current = target + coeff * (current - target);
        return current;
    }

    void process(float* dest, int n) {
        for (int i = 0; i < n; ++i) dest[i] = next();
    }
};

}  // namespace synth
