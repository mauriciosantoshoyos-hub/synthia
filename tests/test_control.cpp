// SPDX-License-Identifier: GPL-3.0-or-later
// Controller maps: the files, what can be assigned, and a pretend APC mini mk2.
#include "control/mapper.h"
#include "core/files.h"
#include "doctest.h"
#include "helpers.h"

#include <map>
#include <set>
#include <thread>
#include <tuple>

using namespace synth;
using namespace test;

namespace {
constexpr const char* kApcPort = "APC mini mk2 Contr";
const std::filesystem::path kMaps = std::filesystem::path(SYNTH_PRESET_DIR).parent_path() / "maps";

MidiEvent control(int number, int value, int channel = 0) {
    return {static_cast<uint8_t>(0xB0 | channel), static_cast<uint8_t>(number), static_cast<uint8_t>(value)};
}

MidiEvent light(int status, int number, int value) {
    return {static_cast<uint8_t>(status), static_cast<uint8_t>(number), static_cast<uint8_t>(value)};
}

/// The engine with an APC mini plugged in.
struct Rig {
    Rig() {
        const MapStore store(kMaps, "/nonexistent");
        REQUIRE(store.problems().empty());
        REQUIRE(store.forPort(kApcPort));
        map = store.forPort(kApcPort)->map;
        mapper.use({{kApcPort, map}});
        e->voices().setVoiceCount(3);
    }
    bool pad(int note) { return mapper.handle(noteOnEvent(0, note, 127), kApcPort); }
    /// The color of a pad now, after taking every change.
    std::map<int, MidiEvent> lights() {
        for (const DeviceMessage& m : mapper.lightChanges(1000)) shown[m.message.data1] = m.message;
        return shown;
    }
    std::unique_ptr<AudioEngine> e = makeEngine();
    ControlTargets targets{*e};
    ControlMapper mapper{targets};
    ControlMap map;
    std::map<int, MidiEvent> shown;
};
}  // namespace

TEST_CASE("every factory map is sound: known targets, one input per control, known lights and colors") {
    auto e = makeEngine();
    const ControlTargets targets(*e);
    const MapStore store(kMaps, "/nonexistent");
    CHECK(store.problems().empty());
    REQUIRE(store.maps().size() >= 1);
    for (const MapStore::Entry& entry : store.maps()) {
        CAPTURE(entry.map.name);
        CHECK(entry.path.stem().string() == entry.map.name);
        std::set<std::string> names;
        std::set<std::tuple<int, int, int>> inputs;
        for (const DeviceControl& c : entry.map.controls) {
            CHECK_MESSAGE(names.insert(c.name).second, c.name);
            CHECK_MESSAGE(inputs.insert({static_cast<int>(c.input.kind), c.input.channel, c.input.number}).second, c.name);
            CHECK_MESSAGE((c.light.empty() || entry.map.lights.count(c.light) == 1), c.name);
        }
        for (const auto& [control, a] : entry.map.assignments) {
            CHECK_MESSAGE(names.count(control) == 1, control);
            CHECK_MESSAGE(targets.find(a.target) != nullptr, a.target);
            CHECK_MESSAGE((a.color.empty() || entry.map.colors.count(a.color) == 1), a.color);
        }
        std::string problem;
        const auto again = parseControlMap(dumpControlMap(entry.map), problem);
        REQUIRE(again);
        CHECK(*again == entry.map);
    }
}

TEST_CASE("everything on the panel can be assigned, and works") {
    auto e = makeEngine();
    const ControlTargets targets(*e);
    e->voices().setVoiceCount(2);
    e->voices().setSelected(1);
    // Every parameter of every voice has an id that leads back to it.
    for (int v = 0; v < kMaxVoices; ++v) {
        const auto check = [&](const char*, ParamOwner& m) {
            for (int i = 0; i < m.paramCount(); ++i) {
                const std::string id = targets.idOf(&m, i);
                CAPTURE(id);
                REQUIRE(targets.find(id));
                REQUIRE(targets.find(ControlTargets::followingSelection(id)));
                CHECK(ControlTargets::forVoice(ControlTargets::followingSelection(id), v) == id);
            }
        };
        e->voices().voice(v).forEachGroup(check);
        check("loop", e->voices().voice(v).looper());
    }
    for (const auto& [id, t] : targets.all()) {
        CAPTURE(id);
        CHECK_FALSE(t.name.empty());
        REQUIRE(t.light);
        t.light();
        if (t.onPanel) CHECK(t.kind == Target::Kind::Action);
        else {
            REQUIRE(t.press);
            t.press();
        }
        if (t.kind == Target::Kind::Action) continue;
        for (const float x : {0.f, 1.f, 0.5f}) {
            t.move(x);
            const float at = t.position();
            CHECK(at >= 0.f);
            CHECK(at <= 1.f);
            if (x != 0.5f && (id.find("voice1") == 0 || id.find("selected") == 0)) CHECK(at == doctest::Approx(x));
        }
    }
    e->voices().setSelected(1);
    targets.find("selected.filters.lp.cutoff")->move(0.f);
    CHECK(e->voices().voice(1).filters().param(FilterBank::PLpCut) == 20.f);
    CHECK(e->voices().voice(0).filters().param(FilterBank::PLpCut) != 20.f);
    CHECK(targets.find("voice1.filters.lp.cutoff")->name == "Voice 1: Low-pass Cutoff");
    CHECK(targets.find("voice1.filters.lp.on")->name == "Voice 1: Low-pass on/off");
    CHECK(ControlTargets::followingSelection("voices.add") == "voices.add");
}

TEST_CASE("the APC mini's faders mix, and wait for the value on the screen") {
    Rig r;
    FinalMixer& mix = r.e->voices().mixer();
    mix.setVoiceLevelDb(1, 0.f);  // at 0.909 of the way up
    CHECK(r.mapper.handle(control(49, 10), kApcPort));
    CHECK(mix.voiceLevelDb(1) == 0.f);  // far away: nothing jumps
    const auto waiting = r.mapper.takeWaiting();
    REQUIRE(waiting);
    CHECK(waiting->control == "Fader 2");
    CHECK(waiting->turnUp);
    r.mapper.handle(control(49, 60), kApcPort);
    CHECK(mix.voiceLevelDb(1) == 0.f);
    r.mapper.handle(control(49, 120), kApcPort);  // a quick move past it takes over
    CHECK(mix.voiceLevelDb(1) == doctest::Approx(-60.f + 66.f * 120.f / 127.f));
    r.mapper.handle(control(49, 0), kApcPort);
    CHECK(mix.voiceLevelDb(1) == kSilentDb);
    mix.setVoiceLevelDb(1, -6.f);  // moved with the mouse: the fader has to catch up again
    r.mapper.handle(control(49, 2), kApcPort);
    CHECK(mix.voiceLevelDb(1) == -6.f);
    CHECK_FALSE(r.mapper.handle(control(49, 90), "Some keyboard"));
}

TEST_CASE("the APC mini's pads work the voices and light up") {
    Rig r;
    VoiceManager& voices = r.e->voices();
    auto lights = r.lights();
    CHECK(lights.size() == 64 + 16);
    const int white = 3, red = 5, green = 21, blue = 45, orange = 9;
    CHECK(lights[56] == light(0x96, 56, white));  // voice 1 is selected: bright
    CHECK(lights[57] == light(0x91, 57, white));  // voice 2 is there: dim
    CHECK(lights[59] == light(0x90, 59, 0));      // voice 4 isn't: dark
    CHECK(r.mapper.lightChanges(1000).empty());

    CHECK(r.pad(58));
    CHECK(voices.selectedIndex() == 2);
    CHECK(r.pad(59));  // a dark pad does nothing
    CHECK(voices.selectedIndex() == 2);
    r.pad(48 + 1);
    CHECK(voices.voice(1).looper().recording());
    CHECK(voices.voice(1).looper().on());
    CHECK(voices.selectedIndex() == 1);  // what is played next is meant for the voice that records
    r.pad(40);
    CHECK(voices.voice(0).looper().on());
    r.pad(32 + 2);
    CHECK(voices.mixer().soloed(2));
    r.pad(24 + 4);
    CHECK(voices.voice(1).seq().step(4).on);  // the steps follow the selection
    r.pad(100);
    CHECK(voices.mixer().muted(0));
    lights = r.lights();
    CHECK(lights[57] == light(0x96, 57, white));
    CHECK(lights[58] == light(0x91, 58, white));
    CHECK(lights[56] == light(0x91, 56, white));
    CHECK(lights[49] == light(0x96, 49, red));
    CHECK(lights[40] == light(0x96, 40, green));
    CHECK(lights[34] == light(0x96, 34, blue));
    CHECK(lights[28] == light(0x96, 28, orange));
    CHECK(lights[100] == light(0x90, 100, 1));
    r.pad(100);
    CHECK(r.lights()[100] == light(0x90, 100, 0));

    r.pad(118);  // adding a voice is the panel's business
    CHECK(r.mapper.takePresses() == std::vector<std::string>{"voices.add"});
    CHECK(r.mapper.takePresses().empty());
    CHECK(r.mapper.handle(noteOffEvent(0, 118), kApcPort));  // no pad ever plays a note
    CHECK(r.pad(122));                                       // not even one without a job

    r.mapper.forgetLights();
    CHECK(r.mapper.lightChanges(30).size() == 30);  // a full redraw comes in portions
    CHECK(r.mapper.lightChanges(1000).size() == 50);
    CHECK(r.mapper.allDark().size() == 80);
}

TEST_CASE("mapping mode: listen for a control and assign it") {
    Rig r;
    r.mapper.listen(true);
    CHECK(r.mapper.handle(control(48, 50), kApcPort));
    CHECK(r.mapper.handle(noteOffEvent(0, 3), kApcPort));
    const auto heard = r.mapper.takeHeard();
    REQUIRE(heard);
    CHECK(heard->input == ControlInput{ControlInput::Kind::Control, 1, 48});
    CHECK(r.e->voices().mixer().voiceLevelDb(0) == 0.f);  // nothing moved
    r.mapper.listen(false);

    ControlMap changed = assigned(r.map, heard->input, "selected.filters.lp.cutoff");
    CHECK(changed.controlsFor("selected.filters.lp.cutoff") == "Fader 1");
    CHECK(changed.controlsFor("voice1.mixer.level").empty());
    changed.pickup = false;
    r.mapper.use({{kApcPort, changed}});
    r.mapper.handle(control(48, 127), kApcPort);
    CHECK(r.e->voices().voice(0).filters().param(FilterBank::PLpCut) == 20000.f);
    CHECK(unassigned(changed, "selected.filters.lp.cutoff").controlsFor("selected.filters.lp.cutoff").empty());
}

TEST_CASE("a keyboard with knobs plays notes, except on keys that got a job") {
    auto e = makeEngine();
    const ControlTargets targets(*e);
    ControlMapper mapper(targets);
    ControlMap map;
    map.name = "Keys";
    map.ports = {"Keys"};
    map.playsNotes = true;
    map = assigned(map, {ControlInput::Kind::Control, 1, 21}, "voice1.dist.dist.mode");
    map = assigned(map, {ControlInput::Kind::Control, 1, 22}, "voice1.dist.dist.on");
    map = assigned(map, {ControlInput::Kind::Note, 1, 36}, "transport.play");
    CHECK(map.controls.size() == 3);
    CHECK(map.controls[0].name == "Knob 21");
    mapper.use({{"Keys", map}});
    CHECK_FALSE(mapper.handle(noteOnEvent(0, 60, 100), "Keys"));
    CHECK_FALSE(mapper.handle(control(1, 80), "Keys"));       // the mod wheel still is one
    CHECK_FALSE(mapper.handle(MidiEvent{0xE0, 0, 0}, "Keys"));
    CHECK_FALSE(mapper.handle(noteOffEvent(0, 36), "Keys"));  // a key held since before the mapping must end
    const bool playing = e->clock().playing();
    CHECK(mapper.handle(noteOnEvent(0, 36, 100), "Keys"));
    CHECK(e->clock().playing() != playing);
    mapper.handle(control(21, 127), "Keys");
    CHECK(e->voices().voice(0).dist().choice(DistortionFx::PMode) == 2);
    // A button that sends 127 and then 0 is one press.
    for (const int value : {127, 0, 127, 0, 127, 0}) mapper.handle(control(22, value), "Keys");
    CHECK(e->voices().voice(0).dist().on());
}

TEST_CASE("map files: own ones come first, and damaged ones are named") {
    const TempDir user("maps");
    MapStore s(kMaps, user.path());
    REQUIRE(s.find("Akai APC mini mk2"));
    CHECK_FALSE(s.remove("Akai APC mini mk2"));
    ControlMap mine = s.find("Akai APC mini mk2")->map;
    mine.pickup = false;
    REQUIRE(s.save(mine));
    CHECK(s.find("Akai APC mini mk2")->own);
    CHECK_FALSE(s.forPort(kApcPort)->map.pickup);
    CHECK(s.maps().size() == MapStore(kMaps, "/nonexistent").maps().size());
    REQUIRE(s.remove("Akai APC mini mk2"));
    CHECK(s.find("Akai APC mini mk2")->map.pickup);

    mine.name = "../odd/name";
    REQUIRE(s.save(mine));
    CHECK(s.find("../odd/name")->path.parent_path() == user.path());
    int count = 0;
    for (const char* bad : {"", "[]", "{}", R"({"name":"x"})", R"({"name":"x","ports":[]})"})
        REQUIRE(writeTextFile(user.path() / ("bad" + std::to_string(++count) + ".json"), bad));
    REQUIRE(writeTextFile(user.path() / "strange.json",
                          R"({"name":"Strange","ports":["S",3],"lights":{"a":7},"colors":{"red":"x","blue":900},"controls":[1,{"name":"k"},{"name":"k","control":1e99,"channel":-4}],"map":{"k":5,"j":{"target":1}}})"));
    s.scan();
    CHECK(s.problems().size() == 5);
    REQUIRE(s.find("Strange"));
    CHECK(s.find("Strange")->map.controls[0].input == ControlInput{ControlInput::Kind::Control, 1, 127});
    auto e = makeEngine();
    const ControlTargets targets(*e);
    ControlMapper mapper(targets);
    mapper.use({{"S", s.find("Strange")->map}});
    mapper.handle(control(127, 5), "S");
}

TEST_CASE("a controller, the panel and the sound can work at the same time") {
    Rig r;
    r.e->voices().setVoiceCount(4);
    std::atomic<bool> done{false};
    std::thread midi([&] {  // every control, over and over
        for (int i = 0; !done; ++i) {
            const DeviceControl& c = r.map.controls[static_cast<std::size_t>(i) % r.map.controls.size()];
            if (c.name == "Side button 8") continue;  // panic would stop the test's sound
            const bool note = c.input.kind == ControlInput::Kind::Note;
            r.mapper.handle(note ? noteOnEvent(0, c.input.number, 127) : control(c.input.number, i * 7 % 128), kApcPort);
        }
    });
    std::thread panel([&] {
        for (int i = 0; !done; ++i) {
            r.mapper.lightChanges(16);
            r.mapper.takePresses();
            r.mapper.takeWaiting();
            if (i % 50 == 0) r.mapper.use({{kApcPort, i % 100 ? r.map : assigned(r.map, {ControlInput::Kind::Note, 1, 0}, "voices.add")}});
            if (i % 70 == 0) r.mapper.forgetLights();
            std::this_thread::yield();
        }
    });
    float loudest = 0.f;
    for (int i = 0; i < (kSlowBuild ? 40 : 200); ++i) {
        const std::vector<float> x = render(*r.e, 1024, {i % 2 ? noteOffEvent(0, 60) : noteOnEvent(0, 60, 100)});
        loudest = std::max(loudest, peak(x));
    }
    done = true;
    midi.join();
    panel.join();
    CHECK(std::isfinite(loudest));
    CHECK(loudest <= 1.f);
}
