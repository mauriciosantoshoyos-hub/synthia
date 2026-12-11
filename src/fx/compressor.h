// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "effect.h"
namespace synth {
class CompressorFx final : public Effect {
public:
    enum Param { POn, PThresh, PRatio, PAttack, PRelease, PKnee, PMakeup, PCount };
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(float* l, float* r, int n, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;
private:
    float thresh_ = -18, ratio_ = 4, atk_ = 0.01f, rel_ = 0.12f, knee_ = 6, makeup_ = 0, env_ = 0;
};
class EqFx final : public Effect {
public:
    enum Param { POn, PLoF, PLoG, PMidF, PMidG, PMidQ, PHiF, PHiG, PCount };
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(float* l, float* r, int n, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;
private:
    struct Bq {
        float b0=1,b1=0,b2=0,a1=0,a2=0,z1l=0,z2l=0,z1r=0,z2r=0;
        void reset() { z1l=z2l=z1r=z2r=0; }
        float tick(float x, float& z1, float& z2) {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    void design();
    Bq lo_, mid_, hi_;
    float loF_=120, loG_=0, midF_=1200, midG_=0, midQ_=1.4f, hiF_=8000, hiG_=0;
};
}  // namespace synth
