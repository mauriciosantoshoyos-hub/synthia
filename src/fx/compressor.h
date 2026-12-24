// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "fx/effect.h"

#include <array>

namespace synth {

/// @brief Return the gain change (0 or less, in dB) for a signal at `levelDb`.
/// @param threshold Level where compression starts, in dB.
/// @param ratio     How many dB of input give one dB of output above the threshold.
/// @param knee      Width in dB of the soft corner around the threshold.
float compressorGainDb(float levelDb, float threshold, float ratio, float knee);

class CompressorFx final : public Effect {
public:
    enum Param { POn, PThresh, PRatio, PAttack, PRelease, PKnee, PMakeup, PCount };
    CompressorFx();

protected:
    void allocate(int maxBlock) override;
    void clear() override;
    void render(float* l, float* r, int n, const Context& ctx) override;

private:
    float env_ = 0.f;
    Smoother makeup_{}, threshold_{}, ratio_{}, knee_{};
};

/// @brief One normalized second-order filter section.
struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
};

struct EqSettings {
    float lowHz, lowDb, midHz, midDb, midQ, highHz, highDb;
};
using EqBands = std::array<Biquad, 3>;

/// @brief Design the low shelf, mid peak and high shelf (RBJ cookbook) for `s` at sample rate `sr`.
EqBands designEq(const EqSettings& s, float sr);

/// @brief Return the EQ's gain in dB at `hz`. The panel draws this curve.
float eqGainDb(const EqBands& bands, float hz, float sr);

class EqFx final : public Effect {
public:
    enum Param { POn, PLoF, PLoG, PMidF, PMidG, PMidQ, PHiF, PHiG, PCount };
    EqFx();
    EqSettings settings() const;

protected:
    void allocate(int maxBlock) override;
    void clear() override;
    void render(float* l, float* r, int n, const Context& ctx) override;

private:
    struct State {
        float z1 = 0, z2 = 0;
    };
    std::array<Smoother, 7> knobs_{};
    EqBands bands_{};  // the filters at the end of the last 32 samples
    State state_[2][3]{};
};

}  // namespace synth
