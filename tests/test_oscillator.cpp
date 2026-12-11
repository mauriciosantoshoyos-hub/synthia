// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "modules/oscillator.h"

#include <cmath>
#include <vector>

using synth::AudioBlock;
using synth::Context;
using synth::Oscillator;

TEST_CASE("oscillator sine at midi 69 is 440 Hz") {
    Oscillator osc;
    osc.prepare(48000.f, 512);
    osc.setNote(69.f);
    osc.setParam(Oscillator::PWave, static_cast<float>(Oscillator::Sine));
    std::vector<float> buf(48000);
    AudioBlock block;
    block.channels[0] = buf.data();
    block.numChannels = 1;
    block.numFrames = 512;
    Context ctx;
    ctx.setSampleRate(48000.f);
    int filled = 0;
    while (filled < 48000) {
        const int n = std::min(512, 48000 - filled);
        block.channels[0] = buf.data() + filled;
        block.numFrames = n;
        osc.process(block, ctx);
        filled += n;
    }
    int zc = 0;
    for (int i = 1; i < 48000; ++i) {
        if (buf[i - 1] < 0.f && buf[i] >= 0.f) ++zc;
    }
    CHECK(zc >= 438);
    CHECK(zc <= 442);
}

TEST_CASE("oscillator output stays finite and in range") {
    Oscillator osc;
    osc.prepare(48000.f, 256);
    osc.setNote(60.f);
    std::vector<float> buf(256);
    AudioBlock block;
    block.channels[0] = buf.data();
    block.numChannels = 1;
    block.numFrames = 256;
    Context ctx;
    ctx.setSampleRate(48000.f);
    for (int wave = 0; wave <= 2; ++wave) {
        osc.setParam(Oscillator::PWave, static_cast<float>(wave));
        osc.reset();
        osc.process(block, ctx);
        for (float s : buf) {
            CHECK(std::isfinite(s));
            CHECK(s >= -1.2f);
            CHECK(s <= 1.2f);
        }
    }
}

TEST_CASE("oscillator octave doubles frequency") {
    Oscillator osc;
    osc.prepare(48000.f, 256);
    osc.setNote(69.f);
    osc.setParam(Oscillator::PWave, 0.f);
    osc.setParam(Oscillator::POctave, 1.f);
    std::vector<float> buf(48000);
    AudioBlock block;
    block.numChannels = 1;
    Context ctx;
    ctx.setSampleRate(48000.f);
    int filled = 0;
    while (filled < 48000) {
        const int n = std::min(256, 48000 - filled);
        block.channels[0] = buf.data() + filled;
        block.numFrames = n;
        osc.process(block, ctx);
        filled += n;
    }
    int zc = 0;
    for (int i = 1; i < 48000; ++i) {
        if (buf[i - 1] < 0.f && buf[i] >= 0.f) ++zc;
    }
    CHECK(zc >= 876);
    CHECK(zc <= 884);
}
