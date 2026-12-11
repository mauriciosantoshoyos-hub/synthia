// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "engine/audio_engine.h"
#include "presets/preset_store.h"

#include <filesystem>

TEST_CASE("preset round-trip restores osc wave and env") {
    synth::AudioEngine a;
    a.prepare(48000.f, 64);
    a.voices().voice(0).osc().setParam(synth::Oscillator::PWave, 1.f);
    a.voices().voice(0).env().setParam(synth::Envelope::PAttack, 0.05f);
    const std::string js = synth::dumpPreset(a, "tmp");
    synth::AudioEngine b;
    b.prepare(48000.f, 64);
    REQUIRE(synth::applyPreset(b, js));
    CHECK(b.voices().voice(0).osc().param(synth::Oscillator::PWave) == doctest::Approx(1.f));
    CHECK(b.voices().voice(0).env().param(synth::Envelope::PAttack) == doctest::Approx(0.05f));
}

TEST_CASE("preset file save and load") {
    auto dir = std::filesystem::temp_directory_path() / "synth-preset-test";
    std::filesystem::create_directories(dir);
    synth::AudioEngine a;
    a.prepare(48000.f, 64);
    a.clock().setBpm(140.f);
    REQUIRE(synth::savePresetFile(a, dir / "x.json", "x"));
    synth::AudioEngine b;
    b.prepare(48000.f, 64);
    REQUIRE(synth::loadPresetFile(b, dir / "x.json"));
    CHECK(b.clock().bpm() == doctest::Approx(140.f));
}

TEST_CASE("factory presets parse") {
    synth::AudioEngine eng;
    eng.prepare(48000.f, 64);
    synth::PresetStore store;
    store.addSearchPath(SYNTH_PRESET_DIR);
    store.scan();
    CHECK(store.names().size() >= 40);
    REQUIRE(store.load(eng, "Saw Bass"));
    CHECK(eng.voices().voice(0).osc().param(synth::Oscillator::PWave) == doctest::Approx(1.f));
    int loaded = 0;
    for (const auto& n : store.names()) {
        CHECK(store.load(eng, n));
        ++loaded;
    }
    CHECK(loaded >= 40);
}
