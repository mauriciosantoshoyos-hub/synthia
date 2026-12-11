// SPDX-License-Identifier: GPL-3.0-or-later
#include "voice_manager.h"

namespace synth {

void VoiceManager::prepare(float sampleRate, int maxBlock) { voice_.prepare(sampleRate, maxBlock); }

void VoiceManager::reset() { voice_.reset(); }

void VoiceManager::process(float* left, float* right, int frames, const Context& ctx,
                           const MidiEvent* events, int eventCount) {
    for (int i = 0; i < eventCount; ++i) {
        const MidiEvent& e = events[i];
        if (e.channel() == 0) voice_.handleMidi(e);
    }
    voice_.process(left, right, frames, ctx);
}

}  // namespace synth
