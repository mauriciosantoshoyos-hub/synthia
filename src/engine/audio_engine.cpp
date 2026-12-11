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

void AudioEngine::panic() { voices_.panic(); }

void AudioEngine::process(float* interleavedStereo, int frames, const MidiEvent* events,
                          int eventCount) {
    frames = std::min(frames, kMaxBlock);
    MidiEvent tmp[64];
    int extra = 0;
    drainMidiTo(tmp, extra, 64);

    MidiEvent all[96];
    int n = 0;
    if (events) {
        for (int i = 0; i < eventCount && n < 96; ++i) all[n++] = events[i];
    }
    for (int i = 0; i < extra && n < 96; ++i) all[n++] = tmp[i];

    bool ticks[32]{};
    ctx_.ticks32 = clock_.advance32(frames, ctx_.sampleRate, ticks, 32);
    ctx_.bpm = clock_.bpm();
    ctx_.playing = clock_.playing();

    std::array<float, kMaxBlock * 2> mix{};
    voices_.process(mix.data(), frames, ctx_, all, n);

    float p = 0.f;
    for (int i = 0; i < frames; ++i) {
        const float l = mix[static_cast<size_t>(i) * 2];
        const float r = mix[static_cast<size_t>(i) * 2 + 1];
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
