// SPDX-License-Identifier: GPL-3.0-or-later
#include "voice.h"

#include "core/dsp.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace synth {

void Voice::prepare(float sampleRate, int maxBlock) {
    (void)maxBlock;
    osc_.prepare(sampleRate, kMaxBlock);
    env_.prepare(sampleRate, kMaxBlock);
    amp_.prepare(sampleRate, kMaxBlock);
    reset();
}

void Voice::reset() {
    osc_.reset();
    env_.reset();
    amp_.reset();
    heldNote_ = -1;
    peak_ = 0.f;
}

void Voice::handleMidi(const MidiEvent& ev) {
    if (ev.isNoteOn()) {
        heldNote_ = ev.data1;
        osc_.setNote(static_cast<float>(ev.data1));
        amp_.setVelocity(ev.data2 / 127.f);
        env_.noteOn();
    } else if (ev.isNoteOff()) {
        if (heldNote_ < 0 || ev.data1 == heldNote_) {
            env_.noteOff();
            heldNote_ = -1;
        }
    } else if (ev.type() == 0xB0 && (ev.data1 == 123 || ev.data1 == 120)) {
        env_.reset();
        heldNote_ = -1;
        peak_ = 0.f;
    }
}

void Voice::process(float* left, float* right, int frames, const Context& ctx) {
    frames = std::min(frames, kMaxBlock);
    AudioBlock oscBlock;
    oscBlock.channels[0] = oscBuf_.data();
    oscBlock.numChannels = 1;
    oscBlock.numFrames = frames;
    osc_.process(oscBlock, ctx);

    AudioBlock envBlock;
    envBlock.channels[0] = envBuf_.data();
    envBlock.numChannels = 1;
    envBlock.numFrames = frames;
    env_.process(envBlock, ctx);

    amp_.setEnv(envBuf_.data(), frames);
    amp_.process(oscBlock, ctx);

    float p = 0.f;
    for (int i = 0; i < frames; ++i) {
        const float s = oscBuf_[static_cast<std::size_t>(i)];
        if (left) left[i] = s;
        if (right) right[i] = s;
        p = std::max(p, std::fabs(s));
    }
    peak_ = p;
}

Module* Voice::moduleByTag(const char* tag) {
    if (!tag) return nullptr;
    if (std::strcmp(tag, "osc") == 0) return &osc_;
    if (std::strcmp(tag, "env") == 0) return &env_;
    if (std::strcmp(tag, "amp") == 0) return &amp_;
    return nullptr;
}

}  // namespace synth
