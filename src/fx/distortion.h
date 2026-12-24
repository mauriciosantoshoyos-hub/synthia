// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "fx/delay_line.h"
#include "fx/effect.h"

#include <array>

namespace synth {

/// @brief Return the distortion curve's output, level-compensated. The panel draws this curve.
/// @param mode  0 soft, 1 hard, 2 fuzz.
/// @param drive The Drive knob, 0..1 (0 to +36 dB into the curve).
float distort(float x, int mode, float drive);

/// @brief Return `x` rounded to a grid of `bits` bits.
float crushBits(float x, float bits);

/// @brief A 2x up- and downsampler, so that distortion harmonics don't fold back as noise.
class Oversampler2x {
public:
    static constexpr int kHalf = 8;                 // non-zero taps on each side of the center
    static constexpr int kDelay = 2 * kHalf - 1;    // round trip, in samples at the normal rate
    void reset();
    /// @brief Turn one sample into two.
    std::array<float, 2> up(float x);
    /// @brief Turn two samples into one.
    float down(float first, float second);

private:
    using History = std::array<float, 2 * kHalf>;
    History in_{}, even_{}, odd_{};
};

class DistortionFx final : public Effect {
public:
    enum Param { POn, PMode, PDrive, PTone, PMix, PCount };
    DistortionFx();

protected:
    void allocate(int maxBlock) override;
    void clear() override;
    void render(float* l, float* r, int n, const Context& ctx) override;

private:
    struct Channel {
        Oversampler2x os{};
        DelayLine dry{};
        float lowpass = 0.f, dcIn = 0.f, dcOut = 0.f;
    };
    Channel ch_[2];
    Smoother drive_{}, tone_{}, mix_{};
    ChoiceFade mode_{};
};

class BitcrusherFx final : public Effect {
public:
    enum Param { POn, PRate, PBits, PMix, PCount };
    BitcrusherFx();

protected:
    void allocate(int maxBlock) override;
    void clear() override;
    void render(float* l, float* r, int n, const Context& ctx) override;

private:
    Smoother mix_{};
    float holdL_ = 0.f, holdR_ = 0.f, phase_ = 1.f;
};

}  // namespace synth
