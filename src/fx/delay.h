// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "effect.h"
#include <vector>
namespace synth {
class DelayFx final : public Effect {
public:
    enum Param { POn, PTime, PFb, PTone, PPing, PMix, PCount };
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(float* l, float* r, int n, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;
    bool hasTail() const override { return tail_ > 1e-4f; }
private:
    std::vector<float> bufL_, bufR_;
    int w_ = 0, cap_ = 0;
    float time_ = 0.375f, fb_ = 0.35f, tone_ = 6000.f, ping_ = 0, lpL_ = 0, lpR_ = 0, tail_ = 0;
};
class ReverbFx final : public Effect {
public:
    enum Param { POn, PType, PSize, PDecay, PDamp, PPredelay, PMix, PCount };
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(float* l, float* r, int n, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;
    bool hasTail() const override { return tail_ > 1e-4f; }
private:
    struct Comb { std::vector<float> b; int w=0; float f=0, d=0, filt=0;
        float tick(float x, float fb, float damp) {
            const float y = b[static_cast<size_t>(w)];
            filt = y + (filt - y) * damp;
            b[static_cast<size_t>(w)] = x + filt * fb;
            w = (w + 1) % static_cast<int>(b.size());
            return y;
        }
    };
    struct Ap { std::vector<float> b; int w=0;
        float tick(float x) {
            const float d = b[static_cast<size_t>(w)];
            const float y = -x + d;
            b[static_cast<size_t>(w)] = x + d * 0.5f;
            w = (w + 1) % static_cast<int>(b.size());
            return y;
        }
    };
    Comb combL_[8], combR_[8];
    Ap apL_[4], apR_[4];
    std::vector<float> pre_;
    int preW_ = 0;
    float type_ = 0, size_ = 0.7f, decay_ = 2.4f, damp_ = 0.25f, preMs_ = 20, tail_ = 0;
};
}  // namespace synth
