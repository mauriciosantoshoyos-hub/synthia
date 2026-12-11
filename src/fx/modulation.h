// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "effect.h"
#include <vector>
namespace synth {
class ChorusFx final : public Effect {
public:
    enum Param { POn, PRate, PDepth, PMix, PCount };
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(float* l, float* r, int n, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;
private:
    std::vector<float> bufL_, bufR_;
    int w_ = 0, cap_ = 0;
    float rate_ = 0.8f, depth_ = 0.45f, ph_ = 0;
};
class FlangerFx final : public Effect {
public:
    enum Param { POn, PRate, PDepth, PFb, PMix, PCount };
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(float* l, float* r, int n, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;
private:
    std::vector<float> bufL_, bufR_;
    int w_ = 0, cap_ = 0;
    float rate_ = 0.2f, depth_ = 0.4f, fb_ = 0.3f, ph_ = 0;
};
class PhaserFx final : public Effect {
public:
    enum Param { POn, PStages, PRate, PDepth, PFb, PMix, PCount };
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(float* l, float* r, int n, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;
private:
    float zL_[12]{}, zR_[12]{};
    float rate_ = 0.4f, depth_ = 0.5f, fb_ = 0.3f, stages_ = 4, ph_ = 0, fbL_ = 0, fbR_ = 0;
};
class TremoloFx final : public Effect {
public:
    enum Param { POn, PShape, PRate, PDepth, PCount };
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(float* l, float* r, int n, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;
private:
    float shape_ = 0, rate_ = 4, depth_ = 0.5f, ph_ = 0;
};
}  // namespace synth
