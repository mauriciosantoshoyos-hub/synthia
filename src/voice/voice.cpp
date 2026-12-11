// SPDX-License-Identifier: GPL-3.0-or-later
#include "voice.h"

#include "core/dsp.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace synth {

void Voice::prepare(float sampleRate, int /*maxBlock*/) {
    osc_.prepare(sampleRate, kMaxBlock);
    noise_.prepare(sampleRate, kMaxBlock);
    mix_.prepare(sampleRate, kMaxBlock);
    filters_.prepare(sampleRate, kMaxBlock);
    env_.prepare(sampleRate, kMaxBlock);
    amp_.prepare(sampleRate, kMaxBlock);
    lfo1_.prepare(sampleRate, kMaxBlock);
    lfo2_.prepare(sampleRate, kMaxBlock);
    dist_.prepare(sampleRate, kMaxBlock);
    crush_.prepare(sampleRate, kMaxBlock);
    comp_.prepare(sampleRate, kMaxBlock);
    eq_.prepare(sampleRate, kMaxBlock);
    chorus_.prepare(sampleRate, kMaxBlock);
    flanger_.prepare(sampleRate, kMaxBlock);
    phaser_.prepare(sampleRate, kMaxBlock);
    tremolo_.prepare(sampleRate, kMaxBlock);
    delay_.prepare(sampleRate, kMaxBlock);
    reverb_.prepare(sampleRate, kMaxBlock);
    reset();
}

void Voice::reset() {
    osc_.reset();
    noise_.reset();
    mix_.reset();
    filters_.reset();
    env_.reset();
    amp_.reset();
    lfo1_.reset();
    lfo2_.reset();
    dist_.reset();
    crush_.reset();
    comp_.reset();
    eq_.reset();
    chorus_.reset();
    flanger_.reset();
    phaser_.reset();
    tremolo_.reset();
    delay_.reset();
    reverb_.reset();
    heldNote_ = -1;
    heldCount_ = 0;
    sustain_ = false;
    sustainedCount_ = 0;
    pitchBend_ = 0.f;
    modWheel_ = 1.f;
    modSeen_ = false;
    peak_ = 0.f;
}

void Voice::setModWheel(float v01) {
    modSeen_ = true;
    modWheel_ = clampf(v01, 0.f, 1.f);
}

static void pushHeld(uint8_t* notes, uint8_t* vels, int& n, uint8_t note, uint8_t vel) {
    for (int i = 0; i < n; ++i) {
        if (notes[i] == note) {
            for (int j = i; j < n - 1; ++j) {
                notes[j] = notes[j + 1];
                vels[j] = vels[j + 1];
            }
            --n;
            break;
        }
    }
    if (n < 16) {
        notes[n] = note;
        vels[n] = vel;
        ++n;
    }
}

static bool popHeld(uint8_t* notes, uint8_t* vels, int& n, uint8_t note) {
    for (int i = 0; i < n; ++i) {
        if (notes[i] == note) {
            for (int j = i; j < n - 1; ++j) {
                notes[j] = notes[j + 1];
                vels[j] = vels[j + 1];
            }
            --n;
            return true;
        }
    }
    return false;
}

void Voice::handleMidi(const MidiEvent& ev) {
    if (ev.isNoteOn()) {
        pushHeld(heldNotes_, heldVels_, heldCount_, ev.data1, ev.data2);
        heldNote_ = ev.data1;
        osc_.setNote(static_cast<float>(ev.data1) + pitchBend_ * bendRange_);
        amp_.setVelocity(ev.data2 / 127.f);
        filters_.setVelocityOct(ev.data2 / 127.f);
        env_.noteOn();
    } else if (ev.isNoteOff()) {
        popHeld(heldNotes_, heldVels_, heldCount_, ev.data1);
        if (sustain_) {
            if (sustainedCount_ < 16) sustained_[sustainedCount_++] = ev.data1;
            return;
        }
        if (heldCount_ > 0) {
            heldNote_ = heldNotes_[heldCount_ - 1];
            osc_.setNote(static_cast<float>(heldNote_) + pitchBend_ * bendRange_);
            amp_.setVelocity(heldVels_[heldCount_ - 1] / 127.f);
        } else {
            env_.noteOff();
            heldNote_ = -1;
        }
    } else if (ev.type() == 0xE0) {
        const int val = (static_cast<int>(ev.data2) << 7) | ev.data1;
        pitchBend_ = (static_cast<float>(val) - 8192.f) / 8192.f;
        if (heldNote_ >= 0) osc_.setNote(static_cast<float>(heldNote_) + pitchBend_ * bendRange_);
    } else if (ev.type() == 0xB0) {
        if (ev.data1 == 1) setModWheel(ev.data2 / 127.f);
        else if (ev.data1 == 64) {
            sustain_ = ev.data2 >= 64;
            if (!sustain_) {
                sustainedCount_ = 0;
                if (heldCount_ == 0) {
                    env_.noteOff();
                    heldNote_ = -1;
                }
            }
        } else if (ev.data1 == 123 || ev.data1 == 120) {
            env_.reset();
            heldNote_ = -1;
            heldCount_ = 0;
            sustainedCount_ = 0;
            peak_ = 0.f;
        }
    }
}

void Voice::process(float* left, float* right, int frames, const Context& ctx) {
    frames = std::min(frames, kMaxBlock);

    if (ctx.ticks32 > 0) {
        std::vector<int> held;
        held.reserve(static_cast<size_t>(heldCount_));
        for (int i = 0; i < heldCount_; ++i) held.push_back(heldNotes_[i]);
        for (int t = 0; t < ctx.ticks32; ++t) {
            if (seq_.on()) {
                int note = 60, vel = 100;
                float gate = 0.5f;
                if (seq_.advance(note, vel, gate)) held.push_back(note);
            }
            if (arp_.on() && !held.empty()) {
                const int n = arp_.next(held);
                if (n >= 0) {
                    osc_.setNote(static_cast<float>(n) + pitchBend_ * bendRange_);
                    if (!legato_) env_.noteOn();
                    heldNote_ = n;
                }
            }
        }
    }

    AudioBlock l1;
    l1.channels[0] = lfo1Buf_.data();
    l1.numChannels = 1;
    l1.numFrames = frames;
    lfo1_.process(l1, ctx);

    AudioBlock l2;
    l2.channels[0] = lfo2Buf_.data();
    l2.numChannels = 1;
    l2.numFrames = frames;
    lfo2_.process(l2, ctx);

    const float centsDepth = lfo1_.param(Lfo::PDepth);
    const float octDepth = lfo2_.param(Lfo::PDepth);
    const float volDepth = lfo2_.param(Lfo::PVolDepth);
    for (int i = 0; i < frames; ++i) {
        centsBuf_[static_cast<size_t>(i)] = lfo1Buf_[static_cast<size_t>(i)] * centsDepth * modWheel_;
        octBuf_[static_cast<size_t>(i)] = lfo2Buf_[static_cast<size_t>(i)] * octDepth;
        const float w = lfo2Buf_[static_cast<size_t>(i)];
        volBuf_[static_cast<size_t>(i)] = 1.f - volDepth + volDepth * (0.5f + 0.5f * w);
    }
    osc_.setPitchModCents(centsBuf_.data(), frames);

    AudioBlock oscBlock;
    oscBlock.channels[0] = oscBuf_.data();
    oscBlock.numChannels = 1;
    oscBlock.numFrames = frames;
    osc_.process(oscBlock, ctx);

    AudioBlock nBlock;
    nBlock.channels[0] = noiseBuf_.data();
    nBlock.numChannels = 1;
    nBlock.numFrames = frames;
    noise_.process(nBlock, ctx);
    mix_.setNoise(noiseBuf_.data(), frames);
    mix_.process(oscBlock, ctx);

    filters_.setCutoffModOct(octBuf_.data(), frames);
    filters_.process(oscBlock, ctx);

    AudioBlock envBlock;
    envBlock.channels[0] = envBuf_.data();
    envBlock.numChannels = 1;
    envBlock.numFrames = frames;
    env_.process(envBlock, ctx);

    amp_.setEnv(envBuf_.data(), frames);
    amp_.setVolMod(volBuf_.data(), frames);
    amp_.process(oscBlock, ctx);

    for (int i = 0; i < frames; ++i) {
        const float s = oscBuf_[static_cast<size_t>(i)];
        if (left) left[i] = s;
        if (right) right[i] = s;
    }
    if (left && right) {
        dist_.process(left, right, frames, ctx);
        crush_.process(left, right, frames, ctx);
        comp_.process(left, right, frames, ctx);
        eq_.process(left, right, frames, ctx);
        chorus_.process(left, right, frames, ctx);
        flanger_.process(left, right, frames, ctx);
        phaser_.process(left, right, frames, ctx);
        tremolo_.process(left, right, frames, ctx);
        delay_.process(left, right, frames, ctx);
        reverb_.process(left, right, frames, ctx);
    }
    float p = 0.f;
    for (int i = 0; i < frames; ++i) {
        const float s = left ? left[i] : oscBuf_[static_cast<size_t>(i)];
        p = std::max(p, std::fabs(s));
    }
    peak_ = p;
}

}  // namespace synth
