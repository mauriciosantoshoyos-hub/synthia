// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/context.h"
#include "core/params.h"
#include "core/smoother.h"

namespace synth {

/// @brief A stereo effect with a click-free on/off switch. Parameter 0 is always the switch.
class Effect : public ParamOwner {
public:
    using ParamOwner::ParamOwner;
    virtual ~Effect() = default;

    /// @brief Allocate everything the effect needs. Never call this on the audio thread.
    void prepare(float sampleRate, int maxBlock);
    /// @brief Forget all sound, as if the effect had never run.
    void reset();
    /// @brief Process a block in place. A switched-off effect costs nothing once its tail ends.
    virtual void process(float* left, float* right, int frames, const Context& ctx);

    /// True while an echo or reverb can still be heard, even with silent input.
    bool hasTail() const { return tailLeft_ > 0; }
    bool on() const { return flag(0); }
    void setOn(bool v) { setParam(0, v ? 1.f : 0.f); }

protected:
    virtual void allocate(int maxBlock) = 0;
    virtual void clear() = 0;
    /// @brief Process a block as if the effect were fully on.
    virtual void render(float* left, float* right, int frames, const Context& ctx) = 0;

    /// @brief Track how long a tail keeps ringing after its input goes quiet.
    /// @param inputPeak   Loudest input sample in this block.
    /// @param tailSamples How long the tail lasts from now.
    void updateTail(float inputPeak, int frames, float tailSamples);

    float sr_ = 48000.f;
    Smoother gate_{};  // 0 = off, 1 = on
    int64_t tailLeft_ = 0;
};

}  // namespace synth
