// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "modules/envelope.h"

#include <cmath>
#include <vector>

using synth::AudioBlock;
using synth::Context;
using synth::Envelope;

static void renderEnv(Envelope& env, std::vector<float>& buf, float sr) {
    AudioBlock block;
    block.numChannels = 1;
    Context ctx;
    ctx.setSampleRate(sr);
    int i = 0;
    while (i < static_cast<int>(buf.size())) {
        const int n = std::min(64, static_cast<int>(buf.size()) - i);
        block.channels[0] = buf.data() + i;
        block.numFrames = n;
        env.process(block, ctx);
        i += n;
    }
}

TEST_CASE("envelope idle is silent") {
    Envelope env;
    env.prepare(48000.f, 64);
    std::vector<float> buf(256, 1.f);
    renderEnv(env, buf, 48000.f);
    for (float s : buf) CHECK(s == 0.f);
}

TEST_CASE("envelope attack reaches near 1 then holds sustain") {
    Envelope env;
    env.prepare(48000.f, 64);
    env.setParam(Envelope::PAttack, 0.01f);
    env.setParam(Envelope::PDecay, 0.02f);
    env.setParam(Envelope::PSustain, 0.6f);
    env.setParam(Envelope::PRelease, 0.05f);
    env.noteOn();
    const int n = 48000;  // 1 s
    std::vector<float> buf(n);
    renderEnv(env, buf, 48000.f);
    float peak = 0.f;
    for (int i = 0; i < 4800; ++i) peak = std::max(peak, buf[static_cast<size_t>(i)]);
    CHECK(peak >= 0.95f);
    const float late = buf[static_cast<size_t>(n / 2)];
    CHECK(late >= 0.55f);
    CHECK(late <= 0.65f);
}

TEST_CASE("envelope release returns to 0") {
    Envelope env;
    env.prepare(48000.f, 64);
    env.setParam(Envelope::PAttack, 0.001f);
    env.setParam(Envelope::PDecay, 0.001f);
    env.setParam(Envelope::PSustain, 1.f);
    env.setParam(Envelope::PRelease, 0.02f);
    env.noteOn();
    std::vector<float> on(2048);
    renderEnv(env, on, 48000.f);
    CHECK(on.back() > 0.5f);
    env.noteOff();
    std::vector<float> off(48000);
    renderEnv(env, off, 48000.f);
    CHECK(off.back() < 1.0e-4f);
    CHECK_FALSE(env.active());
}
