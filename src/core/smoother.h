// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/dsp.h"

#include <cmath>

namespace synth {

/// @brief One-pole smoother (about 5 ms) so that moving a control never clicks.
///
/// The first target after a reset is taken at once: a fresh voice must not fade in from zero.
struct Smoother {
    float current = 0.f;
    float target = 0.f;
    float coeff = 0.f;
    bool primed = false;

    void prepare(float sampleRate, float timeMs = 5.f) {
        const float t = std::max(0.001f, timeMs) * 0.001f;
        coeff = std::exp(-1.f / (t * sampleRate));
        primed = false;
    }
    void reset() { primed = false; }
    void snap(float v) {
        current = target = v;
        primed = true;
    }
    void set(float v) {
        if (primed) target = v;
        else snap(v);
    }
    bool settled() const { return current == target; }

    float next() {
        if (current == target) return current;
        current = target + coeff * (current - target);
        // Land exactly, so settled() becomes true and idle paths can be skipped.
        if (std::fabs(current - target) <= 1.0e-5f * std::max(1.f, std::fabs(target))) current = target;
        return current;
    }
};

}  // namespace synth
