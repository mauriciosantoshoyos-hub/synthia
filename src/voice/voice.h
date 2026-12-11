// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/context.h"
#include "engine/midi_event.h"
#include "modules/amp.h"
#include "modules/envelope.h"
#include "modules/oscillator.h"

#include <array>
#include <cstddef>

namespace synth {

constexpr int kMaxBlock = 1024;

class Voice {
public:
    void prepare(float sampleRate, int maxBlock);
    void reset();
    void process(float* left, float* right, int frames, const Context& ctx);
    void handleMidi(const MidiEvent& ev);

    Oscillator& osc() { return osc_; }
    Envelope& env() { return env_; }
    Amp& amp() { return amp_; }
    const Oscillator& osc() const { return osc_; }
    const Envelope& env() const { return env_; }
    const Amp& amp() const { return amp_; }

    bool active() const { return env_.active(); }
    float peak() const { return peak_; }

    Module* moduleByTag(const char* tag);

private:
    Oscillator osc_;
    Envelope env_;
    Amp amp_;
    std::array<float, kMaxBlock> oscBuf_{};
    std::array<float, kMaxBlock> envBuf_{};
    float peak_ = 0.f;
    int heldNote_ = -1;
};

}  // namespace synth
