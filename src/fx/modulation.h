// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "fx/delay_line.h"
#include "fx/effect.h"

namespace synth {

class ChorusFx final : public Effect {
public:
    enum Param { POn, PRate, PDepth, PMix, PCount };
    ChorusFx();

protected:
    void allocate(int maxBlock) override;
    void clear() override;
    void render(float* l, float* r, int n, const Context& ctx) override;

private:
    DelayLine line_[2];
    Smoother depth_{}, mix_{};
    float phase_ = 0.f;
};

class FlangerFx final : public Effect {
public:
    enum Param { POn, PRate, PDepth, PFb, PMix, PCount };
    FlangerFx();

protected:
    void allocate(int maxBlock) override;
    void clear() override;
    void render(float* l, float* r, int n, const Context& ctx) override;

private:
    DelayLine line_[2];
    Smoother depth_{}, feedback_{}, mix_{};
    float phase_ = 0.f;
};

class PhaserFx final : public Effect {
public:
    enum Param { POn, PStages, PRate, PDepth, PFb, PMix, PCount };
    static constexpr int kMaxStages = 12;
    PhaserFx();

protected:
    void allocate(int maxBlock) override;
    void clear() override;
    void render(float* l, float* r, int n, const Context& ctx) override;

private:
    struct Channel {
        float z[kMaxStages]{};
        float last = 0.f;
    };
    Channel ch_[2]{};
    Smoother depth_{}, feedback_{}, mix_{};
    ChoiceFade stages_{};
    float phase_ = 0.f;
};

/// @brief Return the tremolo's volume, 0..1.
/// @param shape 0 sine, 1 square.
/// @param phase Position in the cycle, 0..1.
/// @param depth How far the volume dips, 0..1.
float tremoloGain(int shape, float phase, float depth);

class TremoloFx final : public Effect {
public:
    enum Param { POn, PShape, PRate, PDepth, PSync, PCount };
    TremoloFx();

protected:
    void allocate(int maxBlock) override;
    void clear() override;
    void render(float* l, float* r, int n, const Context& ctx) override;

private:
    Smoother gain_{};
    float phase_ = 0.f;
};

}  // namespace synth
