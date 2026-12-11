// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/context.h"
#include "core/dsp.h"
#include "core/module.h"

namespace synth {

class Effect {
public:
    virtual ~Effect() = default;
    virtual void prepare(float sampleRate, int maxBlock) = 0;
    virtual void reset() = 0;
    virtual void process(float* left, float* right, int frames, const Context& ctx) = 0;
    virtual const ParamInfo* paramTable(int& count) const = 0;
    virtual void setParam(int index, float value) = 0;
    virtual float param(int index) const = 0;
    virtual bool hasTail() const { return false; }
    bool active() const { return on_ >= 0.5f || hasTail(); }
    void setOn(bool v) { on_ = v ? 1.f : 0.f; }
    bool on() const { return on_ >= 0.5f; }

protected:
    float on_ = 0.f;
    float mix_ = 1.f;
    float sr_ = 48000.f;
};

inline void mixWet(float* l, float* r, const float* wl, const float* wr, int n, float mix) {
    const float d = 1.f - mix;
    for (int i = 0; i < n; ++i) {
        l[i] = d * l[i] + mix * wl[i];
        r[i] = d * r[i] + mix * wr[i];
    }
}

}  // namespace synth
