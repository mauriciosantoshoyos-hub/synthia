// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/files.h"
#include "doctest.h"
#include "helpers.h"
#include "plugin/plugin_params.h"
#include "presets/preset_store.h"

#include <set>
#include <utility>

using namespace synth;
using namespace test;

namespace {
/// A preset folder with two one-voice presets and a setup.
void writeSome(const TempDir& dir) {
    REQUIRE(writeTextFile(dir.path() / "Bass.json", R"({"name":"Bass","category":"Bass","voice":[{"filters":{"lp.cutoff":300}}]})"));
    REQUIRE(writeTextFile(dir.path() / "Lead.json", R"({"name":"Lead","category":"Leads","voice":[{"filters":{"lp.cutoff":5000}}]})"));
    REQUIRE(writeTextFile(dir.path() / "setups" / "Duo.json",
                          R"({"name":"Duo","setup":true,"voices":2,"routing":2,"bpm":90,"mixer":{"master":-3},
                              "voice":[{"name":"Low","osc":{"osc.octave":-1}},{"name":"High","osc":{"osc.octave":1}}]})"));
}
float cutoff(AudioEngine& e, int voice) { return e.voices().voice(voice).filters().param(FilterBank::PLpCut); }
}  // namespace

TEST_CASE("a setup restores every parameter of every voice") {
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
    a->voices().setRouting(Routing::Layered);
    a->clock().setBpm(93.f);
    const std::string saved = dumpSetup(*a, "x");
    auto b = makeEngine();
    REQUIRE(applySetup(*b, saved));
    CHECK(dumpSetup(*b, "x") == saved);

    // One voice on its own, into another place.
    const std::string sound = dumpPreset(a->voices().voice(2), "y", 3);
    REQUIRE(applyPreset(b->voices().voice(5), sound));
    CHECK(dumpPreset(b->voices().voice(5), "y", 3) == sound);
}

TEST_CASE("a preset belongs to one voice and leaves everything else alone") {
    const TempDir dir("one-voice");
    writeSome(dir);
    PresetStore s(dir.path(), "/nonexistent");
    auto e = makeEngine();
    s.clear(*e);
    CHECK(e->voices().voiceCount() == 1);
    e->voices().setVoiceCount(3);
    e->voices().setRouting(Routing::RoundRobin);
    e->clock().setBpm(101.f);
    e->voices().mixer().setVoiceLevelDb(1, -7.f);
    REQUIRE(s.load(*e, 0, "Bass") == PresetResult::Ok);
    REQUIRE(s.load(*e, 1, "Lead") == PresetResult::Ok);
    REQUIRE(s.load(*e, 2, "Bass") == PresetResult::Ok);
    const std::string first = dumpPreset(e->voices().voice(0)), third = dumpPreset(e->voices().voice(2));

    REQUIRE(s.step(*e, 1, 1) == PresetResult::Ok);
    REQUIRE(s.load(*e, 1, "Bass") == PresetResult::Ok);
    CHECK(s.current(0) == "Bass");
    CHECK(dumpPreset(e->voices().voice(0)) == first);
    CHECK(dumpPreset(e->voices().voice(2)) == third);
    CHECK(e->voices().voiceCount() == 3);
    CHECK(e->voices().routing() == Routing::RoundRobin);
    CHECK(e->clock().bpm() == 101.f);
    CHECK(e->voices().mixer().voiceLevelDb(1) == -7.f);

    // Taking voices away and adding them again changes no sound either.
    REQUIRE(s.load(*e, 1, "Lead") == PresetResult::Ok);
    e->voices().setVoiceCount(1);
    render(*e, 9600);
    REQUIRE(s.load(*e, 0, "Lead") == PresetResult::Ok);
    e->voices().setVoiceCount(3);
    render(*e, 256);
    CHECK(cutoff(*e, 1) == 5000.f);
    CHECK(cutoff(*e, 2) == 300.f);
    CHECK(s.current(1) == "Lead");
    CHECK(s.current(2) == "Bass");
}

TEST_CASE("a setup fills all voices, and the old ones can come back") {
    const TempDir dir("setup"), user("setup-user");
    writeSome(dir);
    PresetStore s(dir.path(), user.path());
    auto e = makeEngine();
    s.clear(*e);
    CHECK_FALSE(s.canRestoreVoices());
    e->voices().setVoiceCount(3);
    REQUIRE(s.load(*e, 2, "Lead") == PresetResult::Ok);
    e->voices().voice(2).filters().setParam(FilterBank::PLpCut, 777.f);
    REQUIRE(s.loadSetup(*e, "Duo") == PresetResult::Ok);
    CHECK(e->voices().voiceCount() == 2);
    CHECK(e->clock().bpm() == 90.f);
    CHECK(s.current(0) == "Low");
    CHECK(s.current(1) == "High");
    CHECK(s.current(2) == "Init");
    CHECK_FALSE(s.edited(*e, 0));
    REQUIRE(s.loadSetup(*e, "Duo") == PresetResult::Ok);  // looking further doesn't replace what can come back
    s.restoreVoices(*e);
    CHECK(e->voices().voiceCount() == 3);
    CHECK(s.current(2) == "Lead");
    CHECK(s.edited(*e, 2));
    CHECK(cutoff(*e, 2) == 777.f);

    REQUIRE(s.saveSetup(*e, "Mine", false) == PresetResult::Ok);
    CHECK(s.saveSetup(*e, "Mine", false) == PresetResult::AlreadyExists);
    CHECK(s.rename(PresetKind::Setup, "Duo", "Trio") == PresetResult::FactoryPreset);
    REQUIRE(s.rename(PresetKind::Setup, "Mine", "Trio") == PresetResult::Ok);
    CHECK(s.currentSetup() == "Trio");
    s.clear(*e);
    REQUIRE(PresetStore(dir.path(), user.path()).setups().size() == 2);
    REQUIRE(s.loadSetup(*e, "Trio") == PresetResult::Ok);
    CHECK(s.current(2) == "Lead");
    CHECK(cutoff(*e, 2) == 777.f);
    CHECK(s.remove(PresetKind::Setup, "Trio") == PresetResult::Ok);
    CHECK(s.setups().size() == 1);
}

TEST_CASE("one sound can be spread over all voices to play chords") {
    PresetStore s(SYNTH_PRESET_DIR, "/nonexistent");
    auto e = makeEngine();
    s.clear(*e);
    REQUIRE(s.load(*e, 0, "House Piano") == PresetResult::Ok);
    s.spreadForChords(*e, 0);
    render(*e, 256, {noteOnEvent(0, 60, 100), noteOnEvent(0, 64, 100), noteOnEvent(0, 67, 100)});
    std::set<int> notes;
    for (int v = 0; v < 3; ++v) {
        notes.insert(e->voices().voice(v).soundingNote());
        CHECK(s.current(v) == "House Piano");
        CHECK(dumpPreset(e->voices().voice(v)) == dumpPreset(e->voices().voice(7)));
    }
    CHECK(notes == std::set<int>{60, 64, 67});
    s.restoreVoices(*e);
    CHECK(e->voices().voiceCount() == 1);
}

TEST_CASE("layered voices all play every note") {
    auto e = makeEngine();
    e->voices().setVoiceCount(3);
    e->voices().setRouting(Routing::Layered);
    render(*e, 256, {noteOnEvent(4, 60, 100)});
    for (int v = 0; v < 3; ++v) CHECK(e->voices().voice(v).soundingNote() == 60);
    CHECK(e->voices().voice(3).soundingNote() == -1);
    render(*e, 256, {noteOffEvent(4, 60)});
    for (int v = 0; v < 3; ++v) CHECK(e->voices().voice(v).soundingNote() == -1);
}

TEST_CASE("a preset never inherits from the one before it") {
    PresetStore store(SYNTH_PRESET_DIR, "/nonexistent");
    auto fresh = makeEngine(), used = makeEngine();
    for (const PresetEntry& p : store.sounds()) REQUIRE(store.load(*used, 0, p.name) == PresetResult::Ok);
    REQUIRE(store.load(*used, 0, "Init", true) == PresetResult::Ok);
    CHECK(dumpPreset(used->voices().voice(0)) == dumpPreset(fresh->voices().voice(0)));
    for (const PresetEntry& p : store.setups()) REQUIRE(store.loadSetup(*used, p.name) == PresetResult::Ok);
    store.clear(*used);
    store.clear(*fresh);
    CHECK(dumpSetup(*used) == dumpSetup(*fresh));
}

TEST_CASE("every factory preset and setup loads, makes sound, behaves and can be found") {
    PresetStore store(SYNTH_PRESET_DIR, "/nonexistent");
    CHECK(store.sounds().size() == 90);
    CHECK(store.setups().size() == 22);
    std::set<int> used;
    const auto listen = [](AudioEngine& e) {
        const bool plays = e.voices().voice(0).seq().on();
        const auto x = render(e, 72000, plays ? std::vector<MidiEvent>{} : std::vector{noteOnEvent(0, 48, 100)});
        CHECK(peak(x) > 0.02f);
        CHECK(peak(x) <= 1.f);
    };
    for (const PresetEntry& p : store.sounds()) {
        CAPTURE(p.name);
        CHECK((p.category != kOtherCategory) == (p.name != "Init"));
        used.insert(p.category);
        auto e = makeEngine();
        store.clear(*e);
        REQUIRE(store.load(*e, 0, p.name) == PresetResult::Ok);
        listen(*e);
    }
    CHECK(used.size() == kPresetCategories.size());
    for (const PresetEntry& p : store.setups()) {
        CAPTURE(p.name);
        auto e = makeEngine();
        REQUIRE(store.loadSetup(*e, p.name) == PresetResult::Ok);
        CHECK(e->voices().voiceCount() > 1);
        listen(*e);
    }
}

TEST_CASE("factory presets and setups are equally loud") {
    // Weighted as in ITU-R BS.1770, over the loudest 200 ms, which is about what the ear sums up.
    struct Biquad {
        double b0, b1, b2, a1, a2, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        double operator()(double x) {
            const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = std::exchange(x1, x);
            y2 = std::exchange(y1, y);
            return y;
        }
    };
    const auto loudness = [](const std::vector<float>& x) {
        std::vector<double> energy(x.size() / 2);
        for (std::size_t c = 0; c < 2; ++c) {
            Biquad shelf{1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585};
            Biquad low{1, -2, 1, -1.99004745483398, 0.99007225036621};
            for (std::size_t i = 0; i < energy.size(); ++i) {
                const double y = low(shelf(static_cast<double>(x[2 * i + c])));
                energy[i] += y * y;
            }
        }
        double sum = 0, best = 0;
        for (std::size_t i = 0; i < energy.size(); ++i) {
            sum += energy[i] - (i >= 9600 ? energy[i - 9600] : 0.0);
            best = std::max(best, sum);
        }
        return -0.691 + 10 * std::log10(best / 9600 + 1e-12);
    };
    PresetStore store(SYNTH_PRESET_DIR, "/nonexistent");
    // They were matched over three notes. One note is quicker, and may be off by what a resonance adds.
    const auto check = [&](AudioEngine& e, int note) {
        std::vector<MidiEvent> keys;
        if (!e.voices().voice(0).seq().on()) {
            keys = {noteOnEvent(0, note, 100)};
            if (e.voices().routing() == Routing::RoundRobin)
                for (const int above : {7, 12, 16}) keys.push_back(noteOnEvent(0, note + above, 100));
        }
        CHECK(loudness(render(e, 48000 * 3, keys)) == doctest::Approx(-15).scale(1).epsilon(4.5 / 16));
    };
    int k = 0;
    const auto skip = [&] { return kSlowBuild && ++k % 8; };
    for (const PresetEntry& p : store.sounds()) {
        if (p.name == "Init" || skip()) continue;  // the plain starting point, with every setting at its default
        CAPTURE(p.name);
        auto e = makeEngine();
        store.clear(*e);
        REQUIRE(store.load(*e, 0, p.name) == PresetResult::Ok);
        check(*e, p.category == 0 ? 41 : p.category == 1 ? 65 : 53);
    }
    for (const PresetEntry& p : store.setups()) {
        if (skip()) continue;
        CAPTURE(p.name);
        auto e = makeEngine();
        REQUIRE(store.loadSetup(*e, p.name) == PresetResult::Ok);
        check(*e, 48);
    }
}

TEST_CASE("the output level changes the loudness and nothing else") {
    PresetStore store(SYNTH_PRESET_DIR, "/nonexistent");
    const auto play = [&](float db) {
        auto e = makeEngine();
        store.clear(*e);
        REQUIRE(store.load(*e, 0, "Gravel Bass") == PresetResult::Ok);
        e->voices().voice(0).output().setParam(VoiceOutput::PLevel, db);
        return render(*e, 24000, {noteOnEvent(0, 40, 100)});
    };
    const auto a = play(-20.f), b = play(-8.f);
    float off = 0.f;
    for (std::size_t i = 0; i < a.size(); ++i) off = std::max(off, std::fabs(a[i] * dbToLin(12.f) - b[i]));
    CHECK(off < 1.0e-4f);
}

TEST_CASE("factory presets only name settings that exist") {
    // A misspelled setting would be ignored without a word, and the preset would just sound wrong.
    auto e = makeEngine();
    std::set<std::string> known{"name", "steps", "on", "note", "vel", "gate"};
    e->voices().voice(0).forEachGroup([&](const char* group, ParamOwner& m) {
        known.insert(group);
        for (int i = 0; i < m.paramCount(); ++i) known.insert(m.paramInfo(i).id);
    });
    for (const auto& file : std::filesystem::recursive_directory_iterator(SYNTH_PRESET_DIR)) {
        if (file.path().extension() != ".json") continue;
        CAPTURE(file.path().string());
        const std::string text = readTextFile(file.path()).value_or("");
        const std::size_t voices = text.find("\"voice\":");
        if (voices == std::string::npos) continue;
        // Every quoted word that a colon follows is the name of a setting.
        for (std::size_t open = text.find('"', voices + 8); open != std::string::npos;) {
            const std::size_t close = text.find('"', open + 1);
            const std::string word = text.substr(open + 1, close - open - 1);
            if (text[close + 1] == ':') CHECK_MESSAGE(known.count(word) == 1, word);
            open = text.find('"', close + 1);
        }
    }
}

TEST_CASE("presets from older versions still load") {
    auto e = makeEngine();
    REQUIRE(applySetup(*e, R"({"name":"old","voices":1,"voice":[{"legato":true,"glide":0.5,"arp":{"on":true,"pattern":1,"hold":true}}]})"));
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
    for (const char* bad : {"", "{", "[]", "42", "null", "{\"hello\":1}"}) {
        CHECK_FALSE(applySetup(*e, bad));
        CHECK_FALSE(applyPreset(e->voices().voice(0), bad));
    }
    CHECK(e->clock().bpm() == 77.f);  // untouched
    for (const char* odd : {R"({"voice":7})", R"({"voice":[]})", R"({"voice":[[1]]})"}) CHECK(applyPreset(e->voices().voice(0), odd));
    CHECK(applySetup(*e, R"({"voices":"many","routing":99,"bpm":null,"mixer":[1],"voice":[7,{"osc":3,"seq":{"steps":[1,{"note":"x","vel":-5,"gate":1e99}]}}]})"));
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
    writeSome(factory);
    PresetStore s(factory.path(), user.path() / "presets");
    const auto names = [&] {
        std::vector<std::string> out;
        for (const PresetEntry& p : s.sounds()) out.push_back(p.name);
        return out;
    };
    CHECK(names() == std::vector<std::string>{"Init", "Bass", "Lead"});
    CHECK(s.rename(PresetKind::Sound, "Bass", "Mine") == PresetResult::FactoryPreset);
    CHECK(s.remove(PresetKind::Sound, "Bass") == PresetResult::FactoryPreset);
    CHECK(s.setCategory("Bass", 3) == PresetResult::FactoryPreset);
    CHECK(s.remove(PresetKind::Sound, "Nope") == PresetResult::NotFound);
    CHECK(s.save(*e, 0, "a/b", true) == PresetResult::BadName);

    e->voices().voice(0).filters().setParam(FilterBank::PLpCut, 1500.f);
    REQUIRE(s.save(*e, 0, "Bass", false) == PresetResult::Ok);  // now covers the factory one
    e->voices().voice(0).filters().setParam(FilterBank::PLpCut, 60.f);
    REQUIRE(s.load(*e, 0, "Bass") == PresetResult::Ok);
    CHECK(cutoff(*e, 0) == 1500.f);
    CHECK(s.save(*e, 0, "Bass", false) == PresetResult::AlreadyExists);
    REQUIRE(s.save(*e, 0, "Mine", false, 4) == PresetResult::Ok);
    CHECK(names() == std::vector<std::string>{"Init", "Lead", "Mine", "Bass"});  // saved from Init, so under Other
    REQUIRE(s.setCategory("Bass", 0) == PresetResult::Ok);
    CHECK(names() == std::vector<std::string>{"Init", "Bass", "Lead", "Mine"});
    CHECK(s.rename(PresetKind::Sound, "Mine", "Bass") == PresetResult::AlreadyExists);
    REQUIRE(s.rename(PresetKind::Sound, "Mine", "My pad") == PresetResult::Ok);
    CHECK(s.current(0) == "My pad");
    CHECK(s.sounds()[static_cast<std::size_t>(s.index(0))].category == 4);
    REQUIRE(s.remove(PresetKind::Sound, "Bass") == PresetResult::Ok);
    REQUIRE(s.load(*e, 0, "Bass") == PresetResult::Ok);
    CHECK(cutoff(*e, 0) == 300.f);  // the factory one is back

    CHECK(s.step(*e, 0, -1) == PresetResult::Ok);
    CHECK(s.current(0) == "Init");
    CHECK(s.step(*e, 0, -1) == PresetResult::Ok);
    CHECK(s.current(0) == "My pad");
}

TEST_CASE("unsaved changes survive loading another preset") {
    const TempDir user("recover");
    PresetStore s(SYNTH_PRESET_DIR, user.path());
    auto e = makeEngine();
    REQUIRE(s.load(*e, 0, "Pluck") == PresetResult::Ok);
    REQUIRE(s.load(*e, 1, "Pluck") == PresetResult::Ok);
    CHECK_FALSE(s.edited(*e, 0));
    e->voices().voice(0).filters().setParam(FilterBank::PLpCut, 777.f);
    CHECK(s.edited(*e, 0));
    CHECK_FALSE(s.edited(*e, 1));
    REQUIRE(s.step(*e, 0, 1) == PresetResult::Ok);
    REQUIRE(s.step(*e, 0, 1) == PresetResult::Ok);  // looking further doesn't replace what can come back
    CHECK_FALSE(s.edited(*e, 0));
    CHECK(s.recoverable(0) == "Pluck");
    CHECK(s.recoverable(1).empty());
    s.recover(*e, 0);
    CHECK(s.current(0) == "Pluck");
    CHECK(cutoff(*e, 0) == 777.f);
    CHECK(s.edited(*e, 0));
    CHECK(s.recoverable(0).empty());
    REQUIRE(s.save(*e, 0, "Mine", false) == PresetResult::Ok);
    CHECK_FALSE(s.edited(*e, 0));
}

TEST_CASE("presets are sorted without regard to case, and unusable files are left out") {
    const TempDir user("sorting");
    for (const char* name : {"zebra", "Yak", "apple", ".hidden", " space"})
        REQUIRE(writeTextFile(user.path() / (std::string(name) + ".json"), "{}"));
    std::filesystem::create_directories(user.path() / "folder.json");
    std::vector<std::string> names;
    const PresetStore s("/nonexistent", user.path());
    for (const PresetEntry& p : s.sounds()) names.push_back(p.name);
    CHECK(names == std::vector<std::string>{"Init", "apple", "Yak", "zebra"});
}

TEST_CASE("what older versions saved keeps working") {
    // They saved all voices in one file, next to the presets, and knew no categories.
    const TempDir user("older");
    REQUIRE(writeTextFile(user.path() / "Pluck.json", R"({"name":"Pluck","voices":1,"voice":[{"filters":{"lp.cutoff":444}}]})"));
    REQUIRE(writeTextFile(user.path() / "My band.json", R"({"name":"My band","voices":3,"bpm":99,"voice":[{},{},{"filters":{"lp.cutoff":555}}]})"));
    PresetStore s(SYNTH_PRESET_DIR, user.path());
    auto e = makeEngine();
    REQUIRE(s.load(*e, 1, "Pluck") == PresetResult::Ok);
    CHECK(cutoff(*e, 1) == 444.f);
    CHECK(std::string(kPresetCategories[static_cast<std::size_t>(s.sounds()[static_cast<std::size_t>(s.index(1))].category)]) == "Plucks");
    REQUIRE(s.loadSetup(*e, "My band") == PresetResult::Ok);
    CHECK(e->voices().voiceCount() == 3);
    CHECK(cutoff(*e, 2) == 555.f);
    CHECK(s.isOwn(PresetKind::Setup, "My band"));
    REQUIRE(s.saveSetup(*e, "My band", true) == PresetResult::Ok);
    CHECK_FALSE(std::filesystem::exists(user.path() / "setups" / "My band.json"));  // no second copy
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

TEST_CASE("another preset changes the sound and leaves the pattern alone") {
    const TempDir user("pattern");
    PresetStore s(SYNTH_PRESET_DIR, user.path());
    auto e = makeEngine();
    s.clear(*e);
    Voice& v = e->voices().voice(0);
    const auto notes = [&] {
        std::string out = v.arp().on() ? "arp " : "";
        for (int i = 0; i < kSeqSteps; ++i) out += v.seq().step(i).on ? std::to_string(v.seq().step(i).note) + " " : "- ";
        return out;
    };
    const auto load = [&](const char* name) {
        REQUIRE(s.load(*e, 0, name) == PresetResult::Ok);
        return notes();
    };
    const std::string nothing = notes();
    CHECK(load("Pluck") == nothing);
    const std::string acid = load("Acid Sequence");  // nothing was there, so it brings its own
    CHECK(acid != nothing);
    CHECK_FALSE(s.keptNotes(0));
    CHECK(load("Pluck") == acid);  // a preset without a pattern takes none away
    CHECK(s.keptNotes(0));
    CHECK_FALSE(s.hasOtherNotes(0));
    CHECK_FALSE(s.edited(*e, 0));
    std::string other;  // one that was only loaded makes room for the next one
    for (const PresetEntry& p : s.sounds())
        if (other.empty() && p.name != "Acid Sequence" && p.category == 5 && load(p.name.c_str()) != acid) other = p.name;
    REQUIRE_FALSE(other.empty());
    const std::string others = notes();

    v.seq().setStep(3, {true, 77, 100, 0.5f});  // from here on it is the user's
    v.seq().setParam(Sequencer::PRate, 2.f);
    const std::string mine = notes();
    CHECK(s.edited(*e, 0));
    CHECK_FALSE(s.soundEdited(*e, 0));
    for (const char* name : {"Acid Sequence", "Pluck", "Init", "Acid Sequence"}) CHECK(load(name) == mine);
    CHECK(v.seq().choice(Sequencer::PRate) == 2);
    CHECK(s.hasOtherNotes(0));
    CHECK(s.recoverable(0).empty());  // nothing was lost
    REQUIRE(s.loadNotes(*e, 0) == PresetResult::Ok);
    CHECK(notes() == acid);
    CHECK_FALSE(s.edited(*e, 0));
    s.recover(*e, 0);  // and the user's pattern can come back
    CHECK(notes() == mine);
    REQUIRE(s.load(*e, 0, "Init", true) == PresetResult::Ok);
    CHECK(notes() == nothing);

    // An arpeggiator that was switched on by hand stays. One that a preset brought goes with it.
    v.arp().setParam(Arpeggiator::POn, 1.f);
    CHECK(load("Pluck") == "arp " + nothing);
    // Changes to the sound can still come back, with the pattern.
    v.filters().setParam(FilterBank::PLpCut, 777.f);
    load("Marimba");
    CHECK(s.recoverable(0) == "Pluck");
    // Voices of a setup keep their parts when their sound changes.
    REQUIRE(s.loadSetup(*e, "House Groove") == PresetResult::Ok);
    const std::string bass = notes();
    CHECK(bass != nothing);
    CHECK(load("Pluck") == bass);
    CHECK(v.seq().on());
}
