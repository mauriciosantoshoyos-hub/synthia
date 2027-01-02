// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/dsp.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace synth {

/// Fades and keyframes stand on sixteenth notes. A bar has this many.
constexpr int kSixteenths = 16;
/// The softest and loudest a block can be made.
constexpr float kClipLeastDb = -30.f, kClipMostDb = 6.f;

/// @brief What happens to a block of the song while it plays: its fades, its level, and two controls that move.
///
/// It works on the sound before the track's effects, so echoes of a block that fades out ring on as they should.
struct ClipShape {
    int fadeIn = 0;         // sixteenths, from the beginning of the block
    int fadeOut = 0;        // sixteenths, up to its end
    float levelDb = 0.f;
    float filterFrom = 0.f, filterTo = 0.f;  // -1 dark (a closed low-pass), 0 open, 1 thin (a high-pass)
    float panFrom = 0.f, panTo = 0.f;        // -1 left, 1 right
    bool operator==(const ClipShape&) const = default;
};

/// @brief What a shape asks for at one moment.
struct ClipPoint {
    float gain = 1.f;
    float filter = 0.f;
    float pan = 0.f;
    bool operator==(const ClipPoint&) const = default;
};

/// @brief Return how loud a fade is when `t` of it, 0 to 1, has passed. Squared, because the ear hears ratios.
inline float fadeGain(float t) {
    t = clampf(t, 0.f, 1.f);
    return t * t;
}

/// @brief Return a shape for a block of `bars` bars: inside the limits, and with fades that don't overlap.
///
/// Values are rounded to what packedShape() can hold, so that a shape is the same after it was stored.
inline ClipShape sanitizedShape(const ClipShape& s, int bars) {
    const int all = kSixteenths * std::max(1, bars);
    ClipShape out;
    out.fadeIn = std::clamp(s.fadeIn, 0, all);
    out.fadeOut = std::clamp(s.fadeOut, 0, all - out.fadeIn);
    const auto fine = [](float v) { return std::isfinite(v) ? v : 0.f; };
    const auto share = [&](float v) { return std::round(50.f * clampf(fine(v), -1.f, 1.f)) / 50.f; };
    out.levelDb = std::round(4.f * clampf(fine(s.levelDb), kClipLeastDb, kClipMostDb)) / 4.f;
    out.filterFrom = share(s.filterFrom);
    out.filterTo = share(s.filterTo);
    out.panFrom = share(s.panFrom);
    out.panTo = share(s.panTo);
    return out;
}

/// @brief Return what the shape asks for, `beat` quarter notes into a block that is `beats` long.
inline ClipPoint clipAt(const ClipShape& s, double beats, double beat) {
    const float at = static_cast<float>(4.0 * beat), all = static_cast<float>(4.0 * beats);  // in sixteenths
    const float way = all > 0.f ? clampf(at / all, 0.f, 1.f) : 0.f;
    float gain = dbToLin(s.levelDb);
    if (s.fadeIn > 0) gain *= fadeGain(at / static_cast<float>(s.fadeIn));
    if (s.fadeOut > 0) gain *= fadeGain((all - at) / static_cast<float>(s.fadeOut));
    return {gain, lerp(s.filterFrom, s.filterTo, way), lerp(s.panFrom, s.panTo, way)};
}

/// @brief Put a shape into one number, for the audio thread, and take it out again.
inline uint64_t packedShape(const ClipShape& s) {
    const auto share = [](float v) { return static_cast<uint64_t>(std::lround(50.f * v) + 50); };
    return static_cast<uint64_t>(s.fadeIn) | static_cast<uint64_t>(s.fadeOut) << 14 | static_cast<uint64_t>(std::lround(4.f * (s.levelDb - kClipLeastDb))) << 28 |
           share(s.filterFrom) << 36 | share(s.filterTo) << 43 | share(s.panFrom) << 50 | share(s.panTo) << 57;
}
inline ClipShape unpackedShape(uint64_t w) {
    const auto share = [&](int shift) { return (static_cast<float>(w >> shift & 0x7F) - 50.f) / 50.f; };
    return {static_cast<int>(w & 0x3FFF), static_cast<int>(w >> 14 & 0x3FFF), static_cast<float>(w >> 28 & 0xFF) / 4.f + kClipLeastDb, share(36), share(43), share(50), share(57)};
}

/// @brief The filter of a block: one control that goes from dark over open to thin.
class ClipFilter {
public:
    void prepare(float sampleRate) { rate_ = sampleRate; }
    void clear() { low_ = high_ = {}; }
    /// @brief Filter `frames` samples in place. `amount` has a value from -1 to 1 for each of them.
    void process(float* x, const float* amount, int frames) {
        constexpr int kEvery = 16;  // finding the coefficients for each sample would cost more than the filter
        for (int i = 0; i < frames; ++i) {
            if (i % kEvery == 0) {
                const float a = amount[i];
                low_.tune(a < 0.f ? logLerp(20000.f, 120.f, -a) : 20000.f, rate_);
                high_.tune(a > 0.f ? logLerp(20.f, 5000.f, a) : 20.f, rate_);
            }
            // Around the middle it goes over into the untouched sound, so that open means open.
            const float wet = std::min(1.f, 20.f * std::fabs(amount[i]));
            const float y = high_.highPass(low_.lowPass(x[i]));
            x[i] += wet * (y - x[i]);
        }
    }

private:
    /// A state-variable filter as in FilterBank, with a fixed, slightly raised resonance.
    struct Section {
        static constexpr float kDamping = 1.f;
        float ic1 = 0.f, ic2 = 0.f, a1 = 1.f, a2 = 0.f, a3 = 0.f, band = 0.f;
        void tune(float hz, float rate) {
            const float g = std::tan(0.5f * kTwoPi * std::min(hz, 0.45f * rate) / rate);
            a1 = 1.f / (1.f + g * (g + kDamping));
            a2 = g * a1;
            a3 = g * a2;
        }
        float lowPass(float x) {
            const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.f * v1 - ic1;
            ic2 = 2.f * v2 - ic2;
            band = v1;
            return v2;
        }
        float highPass(float x) {
            const float low = lowPass(x);
            return x - kDamping * band - low;
        }
    };
    float rate_ = 48000.f;
    Section low_{}, high_{};
};

}  // namespace synth
