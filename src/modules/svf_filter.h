// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/module.h"
#include "core/smoother.h"

namespace synth {

// Three parallel TPT/Cytomic SVF sections (LP, HP, BP).
class FilterBank final : public Module {
public:
    enum Param {
        PLpOn,
        PLpCut,
        PLpRes,
        PHpOn,
        PHpCut,
        PHpRes,
        PBpOn,
        PBpCut,
        PBpRes,
        PVelOct,
        PCount
    };

    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(AudioBlock& io, const Context& ctx) override;
    const ParamInfo* paramTable(int& count) const override;
    void setParam(int index, float value) override;
    float param(int index) const override;

    void setCutoffModOct(const float* oct, int n) {
        mod_ = oct;
        modN_ = n;
    }
    void setVelocityOct(float oct) { velOct_ = oct; }

private:
    struct Svf {
        float ic1 = 0, ic2 = 0;
        void reset() { ic1 = ic2 = 0; }
        void tick(float x, float g, float k, float& lp, float& bp, float& hp);
    };

    float sr_ = 48000.f;
    float lpOn_ = 1.f, hpOn_ = 0.f, bpOn_ = 0.f;
    float lpCut_ = 2400.f, hpCut_ = 80.f, bpCut_ = 1000.f;
    float lpRes_ = 0.3f, hpRes_ = 0.f, bpRes_ = 0.2f;
    float velToCut_ = 0.f;
    float velOct_ = 0.f;
    Svf lp_, hp_, bp_;
    Smoother lpCutS_, hpCutS_, bpCutS_;
    const float* mod_ = nullptr;
    int modN_ = 0;
};

}  // namespace synth
