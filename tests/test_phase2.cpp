// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "modules/lfo.h"
#include "modules/mixer.h"
#include "modules/noise.h"
#include "modules/svf_filter.h"

#include <algorithm>
#include <cmath>
#include <vector>

using synth::AudioBlock;
using synth::Context;
using synth::FilterBank;
using synth::Lfo;
using synth::Mixer;
using synth::Noise;

static void fillSine(std::vector<float>& buf, float hz, float sr) {
    for (size_t i = 0; i < buf.size(); ++i)
        buf[i] = std::sin(6.28318530718f * hz * static_cast<float>(i) / sr);
}

static float rms(const std::vector<float>& buf) {
    double a = 0;
    for (float s : buf) a += static_cast<double>(s) * s;
    return static_cast<float>(std::sqrt(a / static_cast<double>(buf.size())));
}

TEST_CASE("noise white has energy when on") {
    Noise n;
    n.prepare(48000.f, 256);
    n.setParam(Noise::POn, 1.f);
    std::vector<float> buf(2048);
    AudioBlock b;
    b.channels[0] = buf.data();
    b.numChannels = 1;
    b.numFrames = 2048;
    Context ctx;
    n.process(b, ctx);
    CHECK(rms(buf) > 0.05f);
}

TEST_CASE("mixer blends osc and silence") {
    Mixer m;
    m.prepare(48000.f, 64);
    m.setParam(Mixer::POsc, 0.5f);
    m.setParam(Mixer::PNoise, 0.f);
    std::vector<float> buf(64, 1.f);
    AudioBlock b;
    b.channels[0] = buf.data();
    b.numChannels = 1;
    b.numFrames = 64;
    Context ctx;
    m.process(b, ctx);
    CHECK(std::fabs(buf[0] - 0.5f) < 1e-5f);
}

TEST_CASE("low-pass at 1 kHz attenuates 10 kHz more than 200 Hz") {
    auto run = [](float hz) {
        FilterBank f;
        f.prepare(48000.f, 256);
        f.setParam(FilterBank::PLpOn, 1.f);
        f.setParam(FilterBank::PHpOn, 0.f);
        f.setParam(FilterBank::PBpOn, 0.f);
        f.setParam(FilterBank::PLpCut, 1000.f);
        f.setParam(FilterBank::PLpRes, 0.f);
        std::vector<float> buf(4800);
        fillSine(buf, hz, 48000.f);
        AudioBlock b;
        b.channels[0] = buf.data();
        b.numChannels = 1;
        b.numFrames = static_cast<int>(buf.size());
        Context ctx;
        ctx.setSampleRate(48000.f);
        f.process(b, ctx);
        // skip filter startup
        std::vector<float> tail(buf.begin() + 400, buf.end());
        return rms(tail);
    };
    const float low = run(200.f);
    const float high = run(10000.f);
    CHECK(low > 0.2f);
    CHECK(high < low * 0.25f);
}

TEST_CASE("lfo at 2 Hz has about two cycles per second") {
    Lfo lfo(0.f, 1.f, 1.f, "");
    lfo.prepare(48000.f, 256);
    lfo.setParam(Lfo::POn, 1.f);
    lfo.setParam(Lfo::PWave, 0.f);
    lfo.setParam(Lfo::PRate, 2.f);
    std::vector<float> buf(48000);
    AudioBlock b;
    b.numChannels = 1;
    Context ctx;
    ctx.setSampleRate(48000.f);
    int filled = 0;
    while (filled < 48000) {
        const int n = std::min(256, 48000 - filled);
        b.channels[0] = buf.data() + filled;
        b.numFrames = n;
        lfo.process(b, ctx);
        filled += n;
    }
    int zc = 0;
    for (int i = 1; i < 48000; ++i)
        if (buf[i - 1] < 0.f && buf[i] >= 0.f) ++zc;
    CHECK(zc >= 1);
    CHECK(zc <= 3);
}
