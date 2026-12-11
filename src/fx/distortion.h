// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "effect.h"
namespace synth {
class DistortionFx final : public Effect {
public:
    enum Param { POn, PMode, PDrive, PTone, PMix, PCount };
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(float* l, float* r, int n, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;
private:
    float mode_ = 0, drive_ = 0.25f, toneHz_ = 4000.f, lpL_ = 0, lpR_ = 0;
};
class BitcrusherFx final : public Effect {
public:
    enum Param { POn, PRate, PBits, PMix, PCount };
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(float* l, float* r, int n, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;
private:
    float rate_ = 12000.f, bits_ = 8.f, holdL_ = 0, holdR_ = 0, acc_ = 0;
};
}  // namespace synth
