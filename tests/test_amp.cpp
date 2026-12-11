// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "modules/amp.h"

#include <cmath>
#include <vector>

using synth::Amp;
using synth::AudioBlock;
using synth::Context;

TEST_CASE("amp 0 dB is unity") {
    Amp amp;
    amp.prepare(48000.f, 64);
    amp.setParam(Amp::PGain, 0.f);
    amp.setParam(Amp::PVelSens, 0.f);
    std::vector<float> buf(64, 0.5f);
    AudioBlock block;
    block.channels[0] = buf.data();
    block.numChannels = 1;
    block.numFrames = 64;
    Context ctx;
    ctx.setSampleRate(48000.f);
    // skip smoother settle
    for (int k = 0; k < 32; ++k) amp.process(block, ctx);
    for (int i = 0; i < 64; ++i) buf[static_cast<size_t>(i)] = 0.5f;
    amp.process(block, ctx);
    for (float s : buf) CHECK(std::fabs(s - 0.5f) < 0.02f);
}

TEST_CASE("amp -6 dB halves level") {
    Amp amp;
    amp.prepare(48000.f, 64);
    amp.setParam(Amp::PGain, -6.f);
    amp.setParam(Amp::PVelSens, 0.f);
    std::vector<float> buf(64, 1.f);
    AudioBlock block;
    block.channels[0] = buf.data();
    block.numChannels = 1;
    block.numFrames = 64;
    Context ctx;
    ctx.setSampleRate(48000.f);
    for (int k = 0; k < 64; ++k) {
        for (float& s : buf) s = 1.f;
        amp.process(block, ctx);
    }
    CHECK(std::fabs(buf.back() - 0.501f) < 0.03f);
}
