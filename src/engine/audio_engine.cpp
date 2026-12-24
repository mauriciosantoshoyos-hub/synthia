// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/audio_engine.h"

#include "core/denormals.h"
#include "core/dsp.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace synth {
namespace {

/// Place an event that arrived at `time` inside the block. Every event waits one block, so the
/// gaps between notes stay exact instead of snapping to block edges.
int liveOffset(double time, double blockTime, int frames, float sampleRate) {
    if (time <= 0.0 || blockTime <= 0.0) return 0;
    const double early = (blockTime - time) * static_cast<double>(sampleRate);
    return static_cast<int>(std::clamp(static_cast<double>(frames) - early, 0.0, static_cast<double>(frames - 1)));
}

/// Data bytes only have seven bits; anything else is not a message we can act on.
bool wellFormed(const MidiEvent& e) { return (e.status & 0x80) && e.data1 < 128 && e.data2 < 128; }

}  // namespace

void AudioEngine::prepare(float sampleRate, int blockSize) {
    sampleRate_ = sampleRate;
    blockSize_ = std::clamp(blockSize, 16, 8192);
    ctx_.setSampleRate(sampleRate);
    ctx_.blockSize = blockSize_;
    voices_.prepare(sampleRate, kMaxBlock);
    reset();
}

void AudioEngine::reset() {
    voices_.reset();
    clock_.reset();
    panelMidi_.clear();
    deviceMidi_.clear();
    scope_.clear();
    peak_ = 0.f;
    load_ = 0.f;
    panic_ = false;
}

void AudioEngine::process(float* out, int frames, const MidiEvent* events, int eventCount, double blockTime) {
    if (!out || frames <= 0) return;
    const auto began = std::chrono::steady_clock::now();
    const ScopedNoDenormals noDenormals;
    if (panic_.exchange(false)) voices_.silenceAll();

    std::array<MidiEvent, kMaxEvents> all{};
    int n = 0;
    const auto add = [&](MidiEvent e, int offset) {
        if (n >= kMaxEvents || !wellFormed(e)) return;
        e.sampleOffset = std::clamp(offset, 0, frames - 1);
        if (e.isNoteOn()) lastNote_ = (e.channel() << 8) | e.data1;
        // Insert in time order; events that share a moment keep their order.
        int i = n++;
        for (; i > 0 && all[static_cast<std::size_t>(i - 1)].sampleOffset > e.sampleOffset; --i)
            all[static_cast<std::size_t>(i)] = all[static_cast<std::size_t>(i - 1)];
        all[static_cast<std::size_t>(i)] = e;
    };
    for (int i = 0; events && i < eventCount; ++i) add(events[i], events[i].sampleOffset);
    MidiEvent e{};
    while (n < kMaxEvents && panelMidi_.pop(e)) add(e, liveOffset(e.time, blockTime, frames, ctx_.sampleRate));
    while (n < kMaxEvents && deviceMidi_.pop(e)) add(e, liveOffset(e.time, blockTime, frames, ctx_.sampleRate));

    int first = 0;
    for (int start = 0; start < frames; start += kMaxBlock) {
        const int size = std::min(kMaxBlock, frames - start);
        int last = first;
        for (; last < n && all[static_cast<std::size_t>(last)].sampleOffset < start + size; ++last)
            all[static_cast<std::size_t>(last)].sampleOffset -= start;
        processChunk(out + start * 2, size, all.data() + first, last - first);
        first = last;
    }

    const std::chrono::duration<float> took = std::chrono::steady_clock::now() - began;
    const float share = took.count() * ctx_.sampleRate / static_cast<float>(frames);
    load_ = load_ + (share > load_ ? 0.3f : 0.02f) * (share - load_);
}

void AudioEngine::processChunk(float* out, int frames, const MidiEvent* events, int eventCount) {
    const BeatSpan span = clock_.advance(frames, ctx_.sampleRate);
    ctx_.bpm = clock_.bpm();
    ctx_.playing = clock_.playing();
    ctx_.restarted = span.restarted;
    ctx_.beatStart = span.start;
    ctx_.beatsPerSample = span.perSample;
    voices_.process(out, frames, ctx_, events, eventCount);

    float peak = peak_;
    for (int i = 0; i < frames * 2; ++i) peak = std::max(peak, std::fabs(out[i]));
    peak_ = peak;
    const float* l = voices_.selectedLeft();
    const float* r = voices_.selectedRight();
    for (int i = 0; i < frames; ++i) scope_.push(0.5f * (l[i] + r[i]));
}

}  // namespace synth
