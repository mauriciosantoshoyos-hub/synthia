// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio_engine.h"

#include "core/dsp.h"

#include <algorithm>
#include <cmath>

namespace synth {

void AudioEngine::prepare(float sampleRate, int blockSize) {
    ctx_.setSampleRate(sampleRate);
    ctx_.blockSize = std::clamp(blockSize, 64, kMaxBlock);
    voices_.prepare(sampleRate, kMaxBlock);
    reset();
}

void AudioEngine::reset() {
    voices_.reset();
    midiIn_.clear();
    scope_.clear();
    peak_ = 0.f;
    ctx_.sampleTime = 0.0;
}

void AudioEngine::pushMidi(const MidiEvent& ev) { midiIn_.push(ev); }

void AudioEngine::drainMidiTo(MidiEvent* dest, int& count, int maxCount) {
    count = 0;
    MidiEvent e{};
    while (count < maxCount && midiIn_.pop(e)) dest[count++] = e;
}

void AudioEngine::panic() {
    MidiEvent e{};
    e.status = 0xB0;
    e.data1 = 123;
    e.data2 = 0;
    voices_.voice().handleMidi(e);
}

void AudioEngine::process(float* interleavedStereo, int frames, const MidiEvent* events,
                          int eventCount) {
    frames = std::min(frames, kMaxBlock);
    MidiEvent tmp[64];
    int extra = 0;
    drainMidiTo(tmp, extra, 64);

    MidiEvent all[96];
    int n = 0;
    for (int i = 0; i < eventCount && n < 96; ++i) all[n++] = events[i];
    for (int i = 0; i < extra && n < 96; ++i) all[n++] = tmp[i];

    voices_.process(left_.data(), right_.data(), frames, ctx_, all, n);

    float p = 0.f;
    for (int i = 0; i < frames; ++i) {
        const float l = left_[static_cast<std::size_t>(i)];
        const float r = right_[static_cast<std::size_t>(i)];
        if (interleavedStereo) {
            interleavedStereo[i * 2] = l;
            interleavedStereo[i * 2 + 1] = r;
        }
        p = std::max(p, std::max(std::fabs(l), std::fabs(r)));
        if ((i & 3) == 0) scope_.push(0.5f * (l + r));
    }
    peak_ = p;
    ctx_.sampleTime += frames;
}

}  // namespace synth
