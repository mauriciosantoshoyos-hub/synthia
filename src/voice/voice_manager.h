// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "voice.h"

namespace synth {

// Phase 1: a single voice on MIDI channel 1 (index 0).
class VoiceManager {
public:
    void prepare(float sampleRate, int maxBlock);
    void reset();
    void process(float* left, float* right, int frames, const Context& ctx, const MidiEvent* events,
                 int eventCount);
    Voice& voice() { return voice_; }
    const Voice& voice() const { return voice_; }

private:
    Voice voice_;
};

}  // namespace synth
