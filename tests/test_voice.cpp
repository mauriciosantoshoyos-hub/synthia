// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "engine/audio_engine.h"
#include "engine/wav_writer.h"
#include "voice/voice.h"

#include <cmath>
#include <string>
#include <vector>

using synth::AudioEngine;
using synth::MidiEvent;
using synth::Voice;

TEST_CASE("voice note on produces sound, note off decays") {
    Voice v;
    v.prepare(48000.f, 256);
    v.osc().setParam(synth::Oscillator::PWave, 1.f);
    MidiEvent on{};
    on.status = 0x90;
    on.data1 = 60;
    on.data2 = 100;
    v.handleMidi(on);
    synth::Context ctx;
    ctx.setSampleRate(48000.f);
    std::vector<float> L(256), R(256);
    v.process(L.data(), R.data(), 256, ctx);
    float peak = 0.f;
    for (float s : L) peak = std::max(peak, std::fabs(s));
    CHECK(peak > 0.01f);

    v.env().setParam(synth::Envelope::PRelease, 0.02f);
    MidiEvent off{};
    off.status = 0x80;
    off.data1 = 60;
    off.data2 = 0;
    v.handleMidi(off);
    for (int i = 0; i < 20; ++i) v.process(L.data(), R.data(), 256, ctx);
    peak = 0.f;
    for (float s : L) peak = std::max(peak, std::fabs(s));
    CHECK(peak < 0.001f);
}

TEST_CASE("engine renders a note and writes wav") {
    AudioEngine eng;
    eng.prepare(48000.f, 256);
    MidiEvent on{};
    on.status = 0x90;
    on.data1 = 69;
    on.data2 = 110;
    std::vector<float> stereo(256 * 2);
    eng.process(stereo.data(), 256, &on, 1);
    float peak = 0.f;
    for (float s : stereo) peak = std::max(peak, std::fabs(s));
    CHECK(peak > 0.01f);

    std::vector<float> all;
    all.reserve(48000 * 2);
    MidiEvent none{};
    for (int i = 0; i < 48000 / 256; ++i) {
        eng.process(stereo.data(), 256, &none, 0);
        all.insert(all.end(), stereo.begin(), stereo.end());
    }
    const std::string path = "/opt/data/cache/scratch/phase1-note.wav";
    CHECK(synth::writeWav(path, all.data(), static_cast<int>(all.size() / 2), 2, 48000));
}
