// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "notes/clock.h"
#include "engine/midi_event.h"
#include "engine/ring_buffer.h"
#include "voice/voice_manager.h"

#include <array>

namespace synth {

class AudioEngine {
public:
    static constexpr int kScopeCap = 4096;

    void prepare(float sampleRate, int blockSize);
    void reset();
    void process(float* interleavedStereo, int frames, const MidiEvent* events, int eventCount);

    void pushMidi(const MidiEvent& ev);
    void drainMidiTo(MidiEvent* dest, int& count, int maxCount);

    VoiceManager& voices() { return voices_; }
    const VoiceManager& voices() const { return voices_; }
    const Context& context() const { return ctx_; }
    float sampleRate() const { return ctx_.sampleRate; }
    int blockSize() const { return ctx_.blockSize; }
    float latencyMs() const {
        return ctx_.sampleRate > 0.f ? 1000.f * static_cast<float>(ctx_.blockSize) / ctx_.sampleRate
                                     : 0.f;
    }

    RingBuffer<float, kScopeCap>& scope() { return scope_; }
    float outputPeak() const { return peak_; }

    void panic();
    Clock& clock() { return clock_; }

private:
    Context ctx_{};
    Clock clock_{};
    VoiceManager voices_{};
    RingBuffer<MidiEvent, 256> midiIn_{};
    RingBuffer<float, kScopeCap> scope_{};
    float peak_ = 0.f;
};

}  // namespace synth
