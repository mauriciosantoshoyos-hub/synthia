// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/files.h"
#include "doctest.h"
#include "helpers.h"
#include "plugin/plugin_params.h"
#include "presets/preset_store.h"

#include <set>

using namespace synth;
using namespace test;

TEST_CASE("a preset restores every parameter of every voice") {
    auto a = makeEngine();
    int k = 0;
    for (int i = 0; i < kMaxVoices; ++i) {
        a->voices().voice(i).forEachGroup([&](const char*, ParamOwner& m) {
            for (int p = 0; p < m.paramCount(); ++p, ++k) {
                const ParamInfo& info = m.paramInfo(p);
                m.setParam(p, info.min + (info.max - info.min) * static_cast<float>(k * 37 % 100) / 100.f);
            }
        });
        a->voices().voice(i).seq().setStep(i, {true, static_cast<uint8_t>(40 + i), 77, 0.3f});
        a->voices().mixer().setVoicePan(i, 0.1f * static_cast<float>(i));
    }
    a->voices().setVoiceCount(3);
    a->voices().setRouting(Routing::RoundRobin);
    a->clock().setBpm(93.f);
    const std::string saved = dumpPreset(*a, "x");
    auto b = makeEngine();
    REQUIRE(applyPreset(*b, saved));
    CHECK(dumpPreset(*b, "x") == saved);
}

TEST_CASE("a preset never inherits from the one before it") {
    PresetStore store(SYNTH_PRESET_DIR, "/nonexistent");
    auto fresh = makeEngine(), used = makeEngine();
    for (const std::string& name : store.names()) REQUIRE(store.load(*used, name) == PresetResult::Ok);
    REQUIRE(store.load(*used, "Init") == PresetResult::Ok);
    REQUIRE(store.load(*fresh, "Init") == PresetResult::Ok);
    CHECK(dumpPreset(*used) == dumpPreset(*fresh));
}

TEST_CASE("every factory preset loads, makes sound and behaves") {
    PresetStore store(SYNTH_PRESET_DIR, "/nonexistent");
    CHECK(store.names().size() >= 40);
    for (const std::string& name : store.names()) {
        CAPTURE(name);
        auto e = makeEngine();
        REQUIRE(store.load(*e, name) == PresetResult::Ok);
        const bool plays = e->voices().voice(0).seq().on();
        const auto x = render(*e, 72000, plays ? std::vector<MidiEvent>{} : std::vector{noteOnEvent(0, 48, 100)});
        CHECK(peak(x) > 0.02f);
        CHECK(peak(x) <= 1.f);
    }
}

TEST_CASE("presets from older versions still load") {
    auto e = makeEngine();
    REQUIRE(applyPreset(*e, R"({"name":"old","voices":1,"voice":[{"legato":true,"glide":0.5,"arp":{"on":true,"pattern":1,"hold":true}}]})"));
    Voice& v = e->voices().voice(0);
    CHECK(v.notes().flag(NoteSettings::PTrigger));
    CHECK(v.notes().param(NoteSettings::PGlide) == doctest::Approx(0.5f));
    CHECK(v.arp().on());
    CHECK(v.arp().pattern() == ArpPattern::Down);
    CHECK(v.arp().flag(Arpeggiator::PHold));
}

TEST_CASE("bad preset files are refused or read safely") {
    auto e = makeEngine();
    e->clock().setBpm(77.f);
    for (const char* bad : {"", "{", "[]", "42", "null", "{\"hello\":1}"}) CHECK_FALSE(applyPreset(*e, bad));
    CHECK(e->clock().bpm() == 77.f);  // untouched
    CHECK(applyPreset(*e, R"({"voices":"many","routing":99,"bpm":null,"mixer":[1],"voice":[7,{"osc":3,"seq":{"steps":[1,{"note":"x","vel":-5,"gate":1e99}]}}]})"));
    CHECK(e->voices().voiceCount() == 2);
    CHECK(e->voices().voice(1).seq().step(1).vel == 1);
}

TEST_CASE("preset names can't leave the folder") {
    for (const char* bad : {"", "../x", "a/b", ".hidden", " x", "x ", "a\nb", "a\\b"}) CHECK_FALSE(validPresetName(bad));
    for (const char* good : {"Warm pad", "Acid 303", "Größe 7"}) CHECK(validPresetName(good));
}

TEST_CASE("the preset store protects factory presets and the user's own") {
    const TempDir factory("factory"), user("user");
    auto e = makeEngine();
    REQUIRE(writeTextFile(factory.path() / "Bass.json", R"({"name":"Bass","bpm":90})"));
    PresetStore s(factory.path(), user.path() / "presets");
    CHECK(s.names() == std::vector<std::string>{"Bass", "Init"});
    CHECK(s.rename("Bass", "Mine") == PresetResult::FactoryPreset);
    CHECK(s.remove("Bass") == PresetResult::FactoryPreset);
    CHECK(s.remove("Nope") == PresetResult::NotFound);
    CHECK(s.save(*e, "a/b", true) == PresetResult::BadName);

    e->clock().setBpm(150.f);
    REQUIRE(s.save(*e, "Bass", false) == PresetResult::Ok);  // now covers the factory one
    e->clock().setBpm(60.f);
    REQUIRE(s.load(*e, "Bass") == PresetResult::Ok);
    CHECK(e->clock().bpm() == 150.f);
    CHECK(s.save(*e, "Bass", false) == PresetResult::AlreadyExists);
    REQUIRE(s.save(*e, "Lead", false) == PresetResult::Ok);
    CHECK(s.rename("Lead", "Bass") == PresetResult::AlreadyExists);
    REQUIRE(s.remove("Bass") == PresetResult::Ok);
    REQUIRE(s.load(*e, "Bass") == PresetResult::Ok);
    CHECK(e->clock().bpm() == 90.f);  // the factory one is back

    CHECK(s.step(*e, 1) == PresetResult::Ok);
    CHECK(s.current() == "Init");
    CHECK(s.step(*e, -1) == PresetResult::Ok);
    CHECK(s.step(*e, -1) == PresetResult::Ok);
    CHECK(s.current() == "Lead");
}

TEST_CASE("unsaved changes survive loading another preset") {
    const TempDir user("recover");
    PresetStore s(SYNTH_PRESET_DIR, user.path());
    auto e = makeEngine();
    REQUIRE(s.load(*e, "Pluck") == PresetResult::Ok);
    CHECK_FALSE(s.edited(*e));
    e->voices().voice(0).filters().setParam(FilterBank::PLpCut, 777.f);
    CHECK(s.edited(*e));
    REQUIRE(s.step(*e, 1) == PresetResult::Ok);
    REQUIRE(s.step(*e, 1) == PresetResult::Ok);  // looking further doesn't replace what can come back
    CHECK_FALSE(s.edited(*e));
    CHECK(s.recoverable() == "Pluck");
    s.recover(*e);
    CHECK(s.current() == "Pluck");
    CHECK(e->voices().voice(0).filters().param(FilterBank::PLpCut) == 777.f);
    CHECK(s.edited(*e));
    CHECK(s.recoverable().empty());
    REQUIRE(s.save(*e, "Mine", false) == PresetResult::Ok);
    CHECK_FALSE(s.edited(*e));
}

TEST_CASE("presets are listed without regard to case, and unusable files are left out") {
    const TempDir user("sorting");
    for (const char* name : {"zebra", "Yak", "apple", ".hidden", " space"})
        REQUIRE(writeTextFile(user.path() / (std::string(name) + ".json"), "{}"));
    CHECK(PresetStore("/nonexistent", user.path()).names() == std::vector<std::string>{"apple", "Init", "Yak", "zebra"});
}

TEST_CASE("plugin parameters are fixed, unique and have real ranges") {
    auto e = makeEngine();
    e->voices().setVoiceCount(1);
    PluginParams p(*e);
    CHECK(p.count() > 400);
    std::set<std::string> ids;
    std::set<uint32_t> hashes;
    for (int i = 0; i < p.count(); ++i) {
        CHECK(ids.insert(p.id(i)).second);
        CHECK(hashes.insert(p.hash(i)).second);
        CHECK(p.info(i).min < p.info(i).max);
    }
    for (const char* id : {"v0.lp.cutoff", "v0.lp.on", "v7.lfo1.rate", "v7.lfo2.rate", "v3.rv.mix", "v0.mix.level", "master.level"})
        CHECK(ids.count(id) == 1);
    int cutoff = 0;
    while (p.id(cutoff) != "v0.lp.cutoff") ++cutoff;
    CHECK(p.info(cutoff).max == 20000.f);
    p.set(cutoff, 1234.f);
    const std::string state = p.stateJson();
    p.set(cutoff, 800.f);
    REQUIRE(p.restoreJson(state));
    CHECK(p.get(cutoff) == doctest::Approx(1234.f));
}
