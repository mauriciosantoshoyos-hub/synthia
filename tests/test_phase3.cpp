// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "engine/audio_engine.h"
#include "voice/voice.h"

#include <algorithm>
#include <cmath>
#include <vector>

using synth::AudioEngine;
using synth::MidiEvent;
using synth::Voice;

TEST_CASE("last note wins then returns to held note") {
    Voice v;
    v.prepare(48000.f, 256);
    MidiEvent a{};
    a.status = 0x90;
    a.data1 = 60;
    a.data2 = 100;
    MidiEvent b = a;
    b.data1 = 64;
    v.handleMidi(a);
    v.handleMidi(b);
    CHECK(v.osc().note() == doctest::Approx(64.f));
    MidiEvent off{};
    off.status = 0x80;
    off.data1 = 64;
    v.handleMidi(off);
    CHECK(v.osc().note() == doctest::Approx(60.f));
}

TEST_CASE("sustain pedal holds after note off") {
    Voice v;
    v.prepare(48000.f, 256);
    MidiEvent on{};
    on.status = 0x90;
    on.data1 = 60;
    on.data2 = 100;
    v.handleMidi(on);
    MidiEvent sus{};
    sus.status = 0xB0;
    sus.data1 = 64;
    sus.data2 = 127;
    v.handleMidi(sus);
    MidiEvent off{};
    off.status = 0x80;
    off.data1 = 60;
    v.handleMidi(off);
    CHECK(v.active());
    sus.data2 = 0;
    v.handleMidi(sus);
    CHECK(v.active());  // envelope still releasing
}

TEST_CASE("eight channels make eight voices") {
    AudioEngine eng;
    eng.prepare(48000.f, 256);
    eng.voices().setVoiceCount(8);
    MidiEvent evs[8];
    for (int i = 0; i < 8; ++i) {
        evs[i].status = static_cast<uint8_t>(0x90 | i);
        evs[i].data1 = static_cast<uint8_t>(48 + i);
        evs[i].data2 = 100;
    }
    std::vector<float> stereo(256 * 2);
    eng.process(stereo.data(), 256, evs, 8);
    float peak = 0.f;
    for (float s : stereo) peak = std::max(peak, std::fabs(s));
    CHECK(peak > 0.01f);
    for (int i = 0; i < 8; ++i) CHECK(eng.voices().voice(i).active());
}

TEST_CASE("limiter keeps full-scale mix at or below 1") {
    AudioEngine eng;
    eng.prepare(48000.f, 256);
    eng.voices().setVoiceCount(8);
    for (int i = 0; i < 8; ++i) {
        eng.voices().voice(i).amp().setParam(synth::Amp::PGain, 12.f);
        eng.voices().mixer().setVoiceLevelDb(i, 6.f);
    }
    eng.voices().mixer().setMasterDb(6.f);
    MidiEvent evs[8];
    for (int i = 0; i < 8; ++i) {
        evs[i].status = static_cast<uint8_t>(0x90 | i);
        evs[i].data1 = 60;
        evs[i].data2 = 127;
    }
    std::vector<float> stereo(256 * 2, 0.f);
    for (int b = 0; b < 20; ++b) eng.process(stereo.data(), 256, b == 0 ? evs : nullptr, b == 0 ? 8 : 0);
    float peak = 0.f;
    for (float s : stereo) peak = std::max(peak, std::fabs(s));
    CHECK(peak <= 1.0001f);
}
