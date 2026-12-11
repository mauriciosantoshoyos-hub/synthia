// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>

namespace synth {

inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline float midiToHz(float note) {
    return 440.f * std::pow(2.f, (note - 69.f) / 12.f);
}

inline float dbToLin(float db) {
    if (db <= -90.f) return 0.f;
    return std::pow(10.f, db * 0.05f);
}

inline float linToDb(float lin) {
    float a = std::fabs(lin);
    if (a < 1.0e-8f) return -90.f;
    return 20.f * std::log10(a);
}

inline float lerp(float a, float b, float t) { return a + (b - a) * t; }

// Map 0..1 through a log range (frequencies, times).
inline float logLerp(float minV, float maxV, float t) {
    t = clampf(t, 0.f, 1.f);
    return minV * std::pow(maxV / minV, t);
}

inline float logUnlerp(float minV, float maxV, float v) {
    v = clampf(v, minV, maxV);
    return std::log(v / minV) / std::log(maxV / minV);
}

// PolyBLEP residual. t and dt in cycles (0..1).
inline float polyblep(float t, float dt) {
    if (dt <= 0.f) return 0.f;
    if (t < dt) {
        float x = t / dt;
        return x + x - x * x - 1.f;
    }
    if (t > 1.f - dt) {
        float x = (t - 1.f) / dt;
        return x * x + x + x + 1.f;
    }
    return 0.f;
}

inline float wrap01(float t) {
    t -= std::floor(t);
    return t;
}

}  // namespace synth
