// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/files.h"
#include "doctest.h"
#include "helpers.h"
#include "plugin/plugin_params.h"
#include "presets/preset_store.h"

#include <array>
#include <optional>
#include <set>
#include <span>
#include <utility>

using namespace synth;
using namespace test;

namespace {
/// A preset folder with two one-track presets and a setup.
void writeSome(const TempDir& dir) {
    REQUIRE(writeTextFile(dir.path() / "Bass.json", R"({"name":"Bass","category":"Bass","voice":[{"filters":{"lp.cutoff":300}}]})"));
    REQUIRE(writeTextFile(dir.path() / "Lead.json", R"({"name":"Lead","category":"Leads","voice":[{"filters":{"lp.cutoff":5000}}]})"));
    REQUIRE(writeTextFile(dir.path() / "setups" / "Duo.json",
                          R"({"name":"Duo","setup":true,"voices":2,"routing":2,"bpm":90,"mixer":{"master":-3},
                              "voice":[{"name":"Low","osc":{"osc.octave":-1}},{"name":"High","osc":{"osc.octave":1}}]})"));
}
float cutoff(AudioEngine& e, int track) { return e.tracks().track(track).filters().param(FilterBank::PLpCut); }
}  // namespace

TEST_CASE("a setup restores every parameter of every track") {
    auto a = makeEngine();
    int k = 0;
    for (int i = 0; i < kMaxTracks; ++i) {
        a->tracks().track(i).forEachGroup([&](const char*, ParamOwner& m) {
            for (int p = 0; p < m.paramCount(); ++p, ++k) {
                const ParamInfo& info = m.paramInfo(p);
                m.setParam(p, info.min + (info.max - info.min) * static_cast<float>(k * 37 % 100) / 100.f);
            }
        });
        a->tracks().track(i).seq().setStep(i, {true, static_cast<uint8_t>(40 + i), 77, 0.3f});
        a->tracks().mixer().setTrackPan(i, 0.1f * static_cast<float>(i));
    }
    a->tracks().setTrackCount(3);
    a->tracks().setRouting(Routing::Layered);
    a->clock().setBpm(93.f);
    const std::string saved = dumpSetup(*a, "x");
    auto b = makeEngine();
    REQUIRE(applySetup(*b, saved));
    CHECK(dumpSetup(*b, "x") == saved);

    // One track on its own, into another place.
    const std::string sound = dumpPreset(a->tracks().track(2), "y", 3);
    REQUIRE(applyPreset(b->tracks().track(5), sound));
    CHECK(dumpPreset(b->tracks().track(5), "y", 3) == sound);
}

TEST_CASE("a preset belongs to one track and leaves everything else alone") {
    const TempDir dir("one-track");
    writeSome(dir);
    PresetStore s(dir.path(), "/nonexistent");
    auto e = makeEngine();
    s.clear(*e);
    CHECK(e->tracks().trackCount() == 1);
    e->tracks().setTrackCount(3);
    e->tracks().setRouting(Routing::RoundRobin);
    e->clock().setBpm(101.f);
    e->tracks().mixer().setTrackLevelDb(1, -7.f);
    REQUIRE(s.load(*e, 0, "Bass") == PresetResult::Ok);
    REQUIRE(s.load(*e, 1, "Lead") == PresetResult::Ok);
    REQUIRE(s.load(*e, 2, "Bass") == PresetResult::Ok);
    const std::string first = dumpPreset(e->tracks().track(0)), third = dumpPreset(e->tracks().track(2));

    REQUIRE(s.step(*e, 1, 1) == PresetResult::Ok);
    REQUIRE(s.load(*e, 1, "Bass") == PresetResult::Ok);
    CHECK(s.current(0) == "Bass");
    CHECK(dumpPreset(e->tracks().track(0)) == first);
    CHECK(dumpPreset(e->tracks().track(2)) == third);
    CHECK(e->tracks().trackCount() == 3);
    CHECK(e->tracks().routing() == Routing::RoundRobin);
    CHECK(e->clock().bpm() == 101.f);
    CHECK(e->tracks().mixer().trackLevelDb(1) == -7.f);

    // Taking tracks away and adding them again changes no sound either.
    REQUIRE(s.load(*e, 1, "Lead") == PresetResult::Ok);
    e->tracks().setTrackCount(1);
    render(*e, 9600);
    REQUIRE(s.load(*e, 0, "Lead") == PresetResult::Ok);
    e->tracks().setTrackCount(3);
    render(*e, 256);
    CHECK(cutoff(*e, 1) == 5000.f);
    CHECK(cutoff(*e, 2) == 300.f);
    CHECK(s.current(1) == "Lead");
    CHECK(s.current(2) == "Bass");
}

TEST_CASE("a setup fills all tracks, and the old ones can come back") {
    const TempDir dir("setup"), user("setup-user");
    writeSome(dir);
    PresetStore s(dir.path(), user.path());
    auto e = makeEngine();
    s.clear(*e);
    CHECK_FALSE(s.canRestoreTracks());
    e->tracks().setTrackCount(3);
    REQUIRE(s.load(*e, 2, "Lead") == PresetResult::Ok);
    e->tracks().track(2).filters().setParam(FilterBank::PLpCut, 777.f);
    REQUIRE(s.loadSetup(*e, "Duo") == PresetResult::Ok);
    CHECK(e->tracks().trackCount() == 2);
    CHECK(e->clock().bpm() == 90.f);
    CHECK(s.current(0) == "Low");
    CHECK(s.current(1) == "High");
    CHECK(s.current(2) == "Init");
    CHECK_FALSE(s.edited(*e, 0));
    REQUIRE(s.loadSetup(*e, "Duo") == PresetResult::Ok);  // looking further doesn't replace what can come back
    s.restoreTracks(*e);
    CHECK(e->tracks().trackCount() == 3);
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

TEST_CASE("layered tracks all play every note") {
    auto e = makeEngine();
    e->tracks().setTrackCount(3);
    e->tracks().setRouting(Routing::Layered);
    render(*e, 256, {noteOnEvent(4, 60, 100)});
    for (int v = 0; v < 3; ++v) CHECK(e->tracks().track(v).soundingNote() == 60);
    CHECK(e->tracks().track(3).soundingNote() == -1);
    render(*e, 256, {noteOffEvent(4, 60)});
    for (int v = 0; v < 3; ++v) CHECK(e->tracks().track(v).soundingNote() == -1);
}

TEST_CASE("a preset never inherits from the one before it") {
    PresetStore store(SYNTH_PRESET_DIR, "/nonexistent");
    auto fresh = makeEngine(), used = makeEngine();
    for (const PresetEntry& p : store.sounds()) REQUIRE(store.load(*used, 0, p.name) == PresetResult::Ok);
    REQUIRE(store.load(*used, 0, "Init", true) == PresetResult::Ok);
    CHECK(dumpPreset(used->tracks().track(0)) == dumpPreset(fresh->tracks().track(0)));
    for (const PresetEntry& p : store.setups()) REQUIRE(store.loadSetup(*used, p.name) == PresetResult::Ok);
    store.clear(*used);
    store.clear(*fresh);
    CHECK(dumpSetup(*used) == dumpSetup(*fresh));
}

TEST_CASE("every factory preset and setup loads, makes sound, behaves and can be found") {
    PresetStore store(SYNTH_PRESET_DIR, "/nonexistent");
    CHECK(store.sounds().size() == 182);
    CHECK(store.setups().size() == 22);
    std::set<int> used;
    const auto listen = [](AudioEngine& e) {
        const bool plays = e.tracks().track(0).seq().on();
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
        CHECK(e->tracks().trackCount() > 1);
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
        if (!e.tracks().track(0).seq().on()) {
            keys = {noteOnEvent(0, note, 100)};
            if (e.tracks().routing() == Routing::RoundRobin)
                for (const int above : {7, 12, 16}) keys.push_back(noteOnEvent(0, note + above, 100));
        }
        CHECK(loudness(render(e, 48000 * 3, keys)) == doctest::Approx(-15).scale(1).epsilon(4.5 / 16));
    };
    int k = 0;
    const auto skip = [&] { return kSlowBuild && ++k % 8; };
    for (const PresetEntry& p : store.sounds()) {
        // Those for the microphone were matched with a voice. See tests/test_mic.cpp.
        if (p.name == "Init" || p.category == kMicCategory || skip()) continue;  // the plain starting point, with every setting at its default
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
        e->tracks().track(0).output().setParam(TrackOutput::PLevel, db);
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
    e->tracks().track(0).forEachGroup([&](const char* group, ParamOwner& m) {
        known.insert(group);
        for (int i = 0; i < m.paramCount(); ++i) known.insert(m.paramInfo(i).id);
    });
    for (const auto& file : std::filesystem::recursive_directory_iterator(SYNTH_PRESET_DIR)) {
        if (file.path().extension() != ".json") continue;
        CAPTURE(file.path().string());
        const std::string text = readTextFile(file.path()).value_or("");
        const std::size_t tracks = text.find("\"voice\":");
        if (tracks == std::string::npos) continue;
        // Every quoted word that a colon follows is the name of a setting.
        for (std::size_t open = text.find('"', tracks + 8); open != std::string::npos;) {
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
    Track& v = e->tracks().track(0);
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
        CHECK_FALSE(applyPreset(e->tracks().track(0), bad));
    }
    CHECK(e->clock().bpm() == 77.f);  // untouched
    for (const char* odd : {R"({"voice":7})", R"({"voice":[]})", R"({"voice":[[1]]})"}) CHECK(applyPreset(e->tracks().track(0), odd));
    CHECK(applySetup(*e, R"({"voices":"many","routing":99,"bpm":null,"mixer":[1],"voice":[7,{"osc":3,"seq":{"steps":[1,{"note":"x","vel":-5,"gate":1e99}]}}]})"));
    CHECK(e->tracks().trackCount() == 2);
    CHECK(e->tracks().track(1).seq().step(1).vel == 1);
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

    e->tracks().track(0).filters().setParam(FilterBank::PLpCut, 1500.f);
    REQUIRE(s.save(*e, 0, "Bass", false) == PresetResult::Ok);  // now covers the factory one
    e->tracks().track(0).filters().setParam(FilterBank::PLpCut, 60.f);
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
    e->tracks().track(0).filters().setParam(FilterBank::PLpCut, 777.f);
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
    // They saved all tracks in one file, next to the presets, and knew no categories.
    const TempDir user("older");
    REQUIRE(writeTextFile(user.path() / "Pluck.json", R"({"name":"Pluck","voices":1,"voice":[{"filters":{"lp.cutoff":444}}]})"));
    REQUIRE(writeTextFile(user.path() / "My band.json", R"({"name":"My band","voices":3,"bpm":99,"voice":[{},{},{"filters":{"lp.cutoff":555}}]})"));
    PresetStore s(SYNTH_PRESET_DIR, user.path());
    auto e = makeEngine();
    REQUIRE(s.load(*e, 1, "Pluck") == PresetResult::Ok);
    CHECK(cutoff(*e, 1) == 444.f);
    CHECK(std::string(kPresetCategories[static_cast<std::size_t>(s.sounds()[static_cast<std::size_t>(s.index(1))].category)]) == "Plucks");
    REQUIRE(s.loadSetup(*e, "My band") == PresetResult::Ok);
    CHECK(e->tracks().trackCount() == 3);
    CHECK(cutoff(*e, 2) == 555.f);
    CHECK(s.isOwn(PresetKind::Setup, "My band"));
    REQUIRE(s.saveSetup(*e, "My band", true) == PresetResult::Ok);
    CHECK_FALSE(std::filesystem::exists(user.path() / "setups" / "My band.json"));  // no second copy
}

TEST_CASE("plugin parameters are fixed, unique and have real ranges") {
    auto e = makeEngine();
    e->tracks().setTrackCount(1);
    PluginParams p(*e);
    CHECK(p.count() > 400);
    std::set<std::string> ids;
    std::set<uint32_t> hashes;
    for (int i = 0; i < p.count(); ++i) {
        CHECK(ids.insert(p.id(i)).second);
        CHECK(hashes.insert(p.hash(i)).second);
        CHECK(p.info(i).min < p.info(i).max);
    }
    // Tracks that came later stand behind everything that was there before, for hosts that count.
    CHECK(p.id(p.count() / 2) == "master.level");
    CHECK(p.id(p.count() / 2 - 1).starts_with("v7."));
    CHECK(p.id(p.count() - 1).starts_with("v15."));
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
    Track& v = e->tracks().track(0);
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
    // Tracks of a setup keep their parts when their sound changes.
    REQUIRE(s.loadSetup(*e, "House Groove") == PresetResult::Ok);
    const std::string bass = notes();
    CHECK(bass != nothing);
    CHECK(load("Pluck") == bass);
    CHECK(v.seq().on());
}

TEST_CASE("a track's name and note are saved with setups and tracks, and presets have nothing to do with them") {
    TempDir dir("labels");
    PresetStore s(SYNTH_PRESET_DIR, dir.path());
    auto e = makeEngine();
    s.clear(*e);
    const auto label = [&](int v) -> TrackLabel& { return e->tracks().track(v).label(); };
    CHECK(s.shownName(*e, 0) == "Init");
    label(0) = {"  ", ""};
    CHECK(s.shownName(*e, 0) == "Init");  // spaces alone can't be seen
    label(0) = {"Verse bass", "Too loud in bar 9"};
    CHECK(s.shownName(*e, 0) == "Verse bass");
    REQUIRE(s.load(*e, 0, "Acid 303") == PresetResult::Ok);
    CHECK(label(0).name == "Verse bass");
    CHECK(s.current(0) == "Acid 303");
    CHECK_FALSE(s.edited(*e, 0));
    CHECK(dumpPreset(e->tracks().track(0)).find("Verse bass") == std::string::npos);
    REQUIRE(s.saveSetup(*e, "Mine", false) == PresetResult::Ok);

    // An exported track brings them along, as another track.
    REQUIRE(s.importTrack(*e, dumpWholeTrack(*e, 0, s.current(0))));
    CHECK(label(1).name == "Verse bass");
    CHECK(label(1).remark == "Too loud in bar 9");
    CHECK(s.current(1) == "Acid 303");

    // Starting over clears them, and what was there can be brought back.
    s.clear(*e);
    CHECK(label(0).name.empty());
    CHECK(label(1).remark.empty());
    s.restoreTracks(*e);
    CHECK(label(1).name == "Verse bass");
    s.clear(*e);
    REQUIRE(s.loadSetup(*e, "Mine") == PresetResult::Ok);
    CHECK(label(0).remark == "Too loud in bar 9");
    CHECK(s.current(0) == "Acid 303");

    // A track of another kind is a new one.
    e->tracks().setTrackCount(1);
    label(1) = {"Old", "old"};
    s.addTrack(*e, true);
    CHECK(label(1).name.empty());
}

TEST_CASE("names and notes from a file are made to fit") {
    auto e = makeEngine();
    const std::string letters = [] {
        std::string out = "x";
        for (int i = 0; i < 400; ++i) out += "ü";
        return out;
    }();
    REQUIRE(applySetup(*e, R"({"voices":3,"voice":[{"title":7,"remark":["a"]},{"title":"a\nb","remark":")" + letters + R"("},{"title":")" + letters + R"("}]})"));
    CHECK(e->tracks().track(0).label().name.empty());
    CHECK(e->tracks().track(0).label().remark.empty());
    CHECK(e->tracks().track(1).label().name == "a b");
    // No letter is cut in half: "x" and as many letters of two bytes as fit.
    CHECK(e->tracks().track(2).label().name == letters.substr(0, TrackLabel::kNameMost - 1));
    CHECK(e->tracks().track(1).label().remark == letters.substr(0, TrackLabel::kRemarkMost - 1));
}

TEST_CASE("every track has a color of its own, until the user says otherwise") {
    TempDir dir("colors");
    PresetStore s(SYNTH_PRESET_DIR, dir.path());
    auto e = makeEngine();
    const auto color = [&](int v) -> std::optional<Rgb>& { return e->tracks().track(v).label().color; };
    const auto allDiffer = [&] {
        std::set<Rgb> seen;
        for (int v = 0; v < e->tracks().trackCount(); ++v) seen.insert(color(v).value());
        return static_cast<int>(seen.size()) == e->tracks().trackCount();
    };
    s.clear(*e);
    while (e->tracks().trackCount() < kMaxTracks) s.addTrack(*e, e->tracks().trackCount() % 2 == 0);
    CHECK(allDiffer());

    // It moves with its track, and one that is added again doesn't get a color that was taken meanwhile.
    const Rgb third = color(2).value(), second = color(1).value();
    s.removeTrack(*e, 1);
    CHECK(color(1) == third);
    color(0) = second;
    s.addTrack(*e, false);
    CHECK(allDiffer());

    // Setups keep what the user chose, even twice the same. Older ones have no colors.
    color(3) = 0x123456;
    color(4) = 0x123456;
    REQUIRE(s.saveSetup(*e, "Mine", false) == PresetResult::Ok);
    s.clear(*e);
    REQUIRE(s.loadSetup(*e, "Mine") == PresetResult::Ok);
    CHECK(color(3) == Rgb{0x123456});
    CHECK(color(4) == Rgb{0x123456});
    REQUIRE(s.loadSetup(*e, "House Groove") == PresetResult::Ok);
    CHECK(e->tracks().trackCount() == 5);
    CHECK(allDiffer());
    REQUIRE(applySetup(*e, R"({"voices":3,"voice":[{},{"color":"#2F80E4"},{"color":"red"}]})"));
    CHECK(color(1) == kTrackColors[0]);
    CHECK(allDiffer());
    CHECK(dumpPreset(e->tracks().track(0)).find("\"color\"") == std::string::npos);
}

TEST_CASE("colors are written and read as text, and new ones can be told apart") {
    CHECK(colorText(0x00A0FF) == "#00a0ff");
    CHECK(parseColor("#00A0ff") == Rgb{0x00A0FF});
    for (const char* bad : {"", "#", "00a0ff", "#00a0f", "#00a0fff", "#00a0fg", "#-1a0ff"}) CHECK_FALSE(parseColor(bad));
    CHECK(spareColor({}) == kTrackColors[0]);
    CHECK(spareColor(std::array<Rgb, 1>{kTrackColors[0]}) == kTrackColors[1]);
    // One that only looks like the first counts as taken.
    CHECK(spareColor(std::array<Rgb, 1>{kTrackColors[0] + 0x050505}) == kTrackColors[1]);
    CHECK(spareColor(std::span(kTrackColors).first(7)) == kTrackColors[7]);
}

TEST_CASE("the store knows whether something would be lost") {
    TempDir dir("unsaved");
    PresetStore s(SYNTH_PRESET_DIR, dir.path());
    auto e = makeEngine();
    s.clear(*e);
    CHECK_FALSE(s.unsaved(*e));
    // Listening changes nothing.
    REQUIRE(s.loadSetup(*e, "House Groove") == PresetResult::Ok);
    e->clock().setPlaying(true);
    render(*e, 48000 * 3, {noteOnEvent(0, 60, 100)});
    e->tracks().setSelected(2);
    CHECK_FALSE(s.unsaved(*e));

    e->tracks().mixer().setTrackLevelDb(1, -9.f);
    CHECK(s.unsaved(*e));
    s.clear(*e);
    CHECK_FALSE(s.unsaved(*e));
    s.restoreTracks(*e);  // what comes back is still not saved
    CHECK(s.unsaved(*e));
    REQUIRE(s.saveSetup(*e, "Mine", false) == PresetResult::Ok);
    CHECK_FALSE(s.unsaved(*e));
    e->tracks().track(0).label().name = "Bass";
    CHECK(s.unsaved(*e));
    s.markSaved(*e);
    CHECK_FALSE(s.unsaved(*e));
    REQUIRE(s.load(*e, 0, "Acid 303") == PresetResult::Ok);
    CHECK(s.unsaved(*e));
    // A preset from the command line is nobody's work.
    s.clear(*e);
    REQUIRE(s.loadNamed(*e, "Acid 303") == PresetResult::Ok);
    CHECK_FALSE(s.unsaved(*e));
}
