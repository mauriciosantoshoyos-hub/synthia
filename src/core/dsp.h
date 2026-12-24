// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace synth {

inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

/// Mixer levels at or below this count as minus infinity.
constexpr float kSilentDb = -60.f;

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

/// Move the phase `t` (in cycles) back into 0..1.
inline float wrap01(float t) {
    t -= std::floor(t);
    return t;
}

constexpr float kTwoPi = 6.283185307179586f;

/// Step a 32-bit generator. Callers use the high bits, because the low ones repeat quickly.
inline uint32_t nextRandom(uint32_t state) { return state * 1664525u + 1013904223u; }

/// Turn a generator state into an index from 0 to `count` - 1.
inline int randomIndex(uint32_t state, int count) {
    return static_cast<int>((static_cast<uint64_t>(state) * static_cast<uint64_t>(count)) >> 32);
}

}  // namespace synth
