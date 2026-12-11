// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "context.h"

namespace synth {

struct AudioBlock {
    float* channels[2] = {nullptr, nullptr};
    int numChannels = 1;
    int numFrames = 0;

    float* mono() { return channels[0]; }
    const float* mono() const { return channels[0]; }
};

enum class ParamCurve { Linear, Log, Db };

struct ParamInfo {
    const char* id = "";
    const char* name = "";
    float min = 0.f;
    float max = 1.f;
    float defaultValue = 0.f;
    const char* unit = "";
    ParamCurve curve = ParamCurve::Linear;
    bool automatable = true;
};

class Module {
public:
    virtual ~Module() = default;
    virtual void prepare(float sampleRate, int maxBlock) = 0;
    virtual void reset() = 0;
    virtual void process(AudioBlock& io, const Context& ctx) = 0;
    virtual const ParamInfo* paramTable(int& count) const = 0;
    virtual void setParam(int index, float value) = 0;
    virtual float param(int index) const = 0;
};

}  // namespace synth
