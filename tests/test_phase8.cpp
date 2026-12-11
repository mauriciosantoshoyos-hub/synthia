// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "plugin/plugin_params.h"

TEST_CASE("plugin params are fixed across 8 voices") {
    synth::AudioEngine eng;
    eng.prepare(48000.f, 64);
    eng.voices().setVoiceCount(1);
    synth::PluginParams a;
    a.bind(eng);
    const int n = a.count();
    CHECK(n > 100);
    eng.voices().setVoiceCount(8);
    synth::PluginParams b;
    b.bind(eng);
    CHECK(b.count() == n);
    CHECK(a.id(0).rfind("v0.", 0) == 0);
}

TEST_CASE("plugin param set/get cutoff and JSON state") {
    synth::AudioEngine eng;
    eng.prepare(48000.f, 64);
    synth::PluginParams p;
    p.bind(eng);
    int idx = -1;
    for (int i = 0; i < p.count(); ++i) {
        if (p.id(i) == "v0.lp.cutoff") idx = i;
    }
    REQUIRE(idx >= 0);
    p.set(idx, 1234.f);
    CHECK(p.get(idx) == doctest::Approx(1234.f));
    const std::string st = p.stateJson();
    p.set(idx, 800.f);
    REQUIRE(p.restoreJson(st));
    CHECK(p.get(idx) == doctest::Approx(1234.f));
}
