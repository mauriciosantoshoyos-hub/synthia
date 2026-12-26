// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/dsp.h"

#include <algorithm>
#include <cmath>

namespace synth {

/// @brief One-pole smoother (about 5 ms) so that moving a control never clicks.
///
/// The first target after a reset is taken at once: a fresh track must not fade in from zero.
struct Smoother {
    float current = 0.f;
    float target = 0.f;
    float coeff = 0.f;
    /// How close counts as arrived, relative to the target. The last bit is a jump, so it must be inaudible.
    float landing = 1.0e-5f;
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
        if (std::fabs(current - target) <= landing * std::max(1.f, std::fabs(target))) current = target;
        return current;
    }
};

/// @brief Crossfades from one choice to the next, so that switching a shape in mid-note doesn't click.
///
/// As with Smoother, the first choice after a reset is taken at once.
struct ChoiceFade {
    int before = 0;
    int now = 0;
    float mix = 1.f;  // 0 = all `before`, 1 = all `now`
    float step = 1.f;
    bool primed = false;

    void prepare(float sampleRate, float timeMs = 8.f) {
        step = 1.f / std::max(1.f, timeMs * 0.001f * sampleRate);
        primed = false;
    }
    void reset() { primed = false; }
    /// @brief Ask for `choice`. A change that comes during a fade waits for the fade to end.
    void set(int choice) {
        if (!primed) {
            before = now = choice;
            mix = 1.f;
            primed = true;
        } else if (!fading() && choice != now) {
            before = now;
            now = choice;
            mix = 0.f;
        }
    }
    bool fading() const { return mix < 1.f; }
    float next() { return mix = std::min(1.f, mix + step); }
};

}  // namespace synth
