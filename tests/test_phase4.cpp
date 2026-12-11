// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "engine/audio_engine.h"
#include "fx/delay.h"
#include "fx/distortion.h"

#include <algorithm>
#include <cmath>
#include <vector>

using synth::AudioEngine;
using synth::DelayFx;
using synth::DistortionFx;
using synth::MidiEvent;

TEST_CASE("distortion tanh stays finite") {
    DistortionFx d;
    d.prepare(48000.f, 64);
    d.setParam(DistortionFx::POn, 1.f);
    d.setParam(DistortionFx::PDrive, 1.f);
    std::vector<float> l(64, 0.9f), r(64, -0.9f);
    synth::Context ctx;
    d.process(l.data(), r.data(), 64, ctx);
    for (float s : l) CHECK(std::isfinite(s));
}

TEST_CASE("delay wet mix is audible later") {
    DelayFx d;
    d.prepare(48000.f, 64);
    d.setParam(DelayFx::POn, 1.f);
    d.setParam(DelayFx::PTime, 0.01f);
    d.setParam(DelayFx::PMix, 1.f);
    d.setParam(DelayFx::PFb, 0.f);
    std::vector<float> l(960, 0.f), r(960, 0.f);
    l[0] = r[0] = 1.f;
    synth::Context ctx;
    ctx.setSampleRate(48000.f);
    d.process(l.data(), r.data(), 960, ctx);
    float later = 0.f;
    for (int i = 470; i < 520; ++i) later = std::max(later, std::fabs(l[static_cast<size_t>(i)]));
    CHECK(later > 0.01f);
}

TEST_CASE("parallel and serial eight-voice renders match") {
    auto run = [](bool par) {
        AudioEngine eng;
        eng.prepare(48000.f, 256);
        eng.voices().setVoiceCount(8);
        eng.voices().setParallel(par);
        MidiEvent evs[8];
        for (int i = 0; i < 8; ++i) {
            evs[i].status = static_cast<uint8_t>(0x90 | i);
            evs[i].data1 = static_cast<uint8_t>(48 + i);
            evs[i].data2 = 100;
        }
        std::vector<float> stereo(256 * 2);
        eng.process(stereo.data(), 256, evs, 8);
        return stereo;
    };
    const auto a = run(false);
    const auto b = run(true);
    REQUIRE(a.size() == b.size());
    for (size_t i = 0; i < a.size(); ++i) CHECK(std::fabs(a[i] - b[i]) < 1.0e-5f);
}
