// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/context.h"
#include "core/params.h"

namespace synth {

struct AudioBlock {
    float* channels[2] = {nullptr, nullptr};
    int numChannels = 1;
    int numFrames = 0;

    float* mono() { return channels[0]; }
    const float* mono() const { return channels[0]; }
};

/// @brief Wrap one mono buffer of `frames` samples as an AudioBlock.
inline AudioBlock monoBlock(float* data, int frames) {
    AudioBlock b;
    b.channels[0] = data;
    b.numFrames = frames;
    return b;
}

/// @brief A mono stage of the voice's sound path.
class Module : public ParamOwner {
public:
    using ParamOwner::ParamOwner;
    virtual ~Module() = default;
    virtual void prepare(float sampleRate, int maxBlock) = 0;
    virtual void reset() = 0;
    virtual void process(AudioBlock& io, const Context& ctx) = 0;
};

}  // namespace synth
