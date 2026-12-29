// SPDX-License-Identifier: GPL-3.0-or-later
// Recording, looping, mute and solo, the click, and which track the keyboard plays.
#include "doctest.h"
#include "helpers.h"
#include "presets/preset_store.h"

#include <set>

using namespace synth;
using namespace test;

namespace {
constexpr int kBeat = 24000;  // samples per quarter note at 120 BPM and 48 kHz

/// An engine whose transport starts at beat 0 with the next block, with a one-bar loop on track 1.
std::unique_ptr<AudioEngine> looping(float snap = 0.f) {
    auto e = makeEngine();
    e->tracks().track(0).looper().setParam(Looper::PBars, 0.f);
    e->tracks().track(0).looper().setParam(Looper::PQuantize, snap);
    return e;
}
/// Render `samples` and list when a new note starts, as (sample, note).
std::vector<std::pair<int, int>> onsets(AudioEngine& e, int samples, int track = 0) {
    std::vector<std::pair<int, int>> out;
    int last = e.tracks().track(track).soundingNote();
    for (int at = 0; at < samples; at += 32) {
        render(e, 32);
        const int now = e.tracks().track(track).soundingNote();
        if (now >= 0 && now != last) out.emplace_back(at, now);
        last = now;
    }
    return out;
}
}  // namespace

TEST_CASE("what is played while recording comes back on every round") {
    auto e = looping();
    Looper& loop = e->tracks().track(0).looper();
    e->record(0, true);
    CHECK(loop.on());
    render(*e, kBeat);                               // beat 1: nothing yet
    render(*e, kBeat / 2, {noteOnEvent(0, 60, 90)});  // beat 2, held for half a beat
    render(*e, kBeat / 2, {noteOffEvent(0, 60)});
    render(*e, kBeat / 4, {noteOnEvent(0, 67, 50)});  // beat 3
    render(*e, kBeat * 7 / 4, {noteOffEvent(0, 67)});
    REQUIRE(loop.size() == 2);
    CHECK(loop.note(0) == LoopNote{kLoopTicks, kLoopTicks / 2, 60, 90});
    CHECK(loop.note(1) == LoopNote{2 * kLoopTicks, kLoopTicks / 4, 67, 50});
    e->record(0, false);
    CHECK(loop.on());
    for (int round = 0; round < 3; ++round) {
        const auto heard = onsets(*e, 4 * kBeat);
        REQUIRE(heard.size() == 2);
        CHECK(std::abs(heard[0].first - kBeat) <= 32);
        CHECK(heard[0].second == 60);
        CHECK(std::abs(heard[1].first - 2 * kBeat) <= 32);
        CHECK(heard[1].second == 67);
    }
    CHECK(loop.size() == 2);  // playing back records nothing
    e->loop(0, false);
    CHECK(onsets(*e, 4 * kBeat).empty());
    CHECK(e->clock().playing());
}

TEST_CASE("recording goes on over the loop, and a note isn't heard twice on its own round") {
    auto e = looping(3.f);  // snap to eighths, so late notes move and early ones move ahead
    e->record(0, true);
    render(*e, kBeat - 2000);
    const auto live = render(*e, 1000, {noteOnEvent(0, 60, 100)});
    render(*e, 256, {noteOffEvent(0, 60)});
    CHECK(onsets(*e, 2 * kBeat).empty());  // it snapped to beat 2, which is just ahead, and stays silent there
    CHECK(e->tracks().track(0).looper().note(0).start == kLoopTicks);
    render(*e, kBeat);  // into the next round
    render(*e, 1000, {noteOnEvent(0, 72, 100)});
    render(*e, 256, {noteOffEvent(0, 72)});
    CHECK(e->tracks().track(0).looper().size() == 2);
}

TEST_CASE("a note held past the end of the loop plays across it") {
    auto e = looping();
    e->record(0, true);
    render(*e, 3 * kBeat + kBeat / 2);
    render(*e, kBeat, {noteOnEvent(0, 60, 100)});  // from 4.5 to 1.5
    render(*e, kBeat, {noteOffEvent(0, 60)});
    e->record(0, false);
    CHECK(e->tracks().track(0).looper().note(0).length == kLoopTicks);
    render(*e, 2 * kBeat + 256);  // just into the held note on the next round
    CHECK(e->tracks().track(0).soundingNote() == 60);
    render(*e, kBeat / 2 + 256);  // past the end of the loop
    CHECK(e->tracks().track(0).soundingNote() == 60);
    render(*e, kBeat / 2);
    CHECK(e->tracks().track(0).soundingNote() == -1);
}

TEST_CASE("nothing hangs when a loop stops in the middle of a note") {
    for (int way = 0; way < 5; ++way) {
        CAPTURE(way);
        auto e = looping();
        Looper& loop = e->tracks().track(0).looper();
        loop.setNotes({{0, 4 * kLoopTicks - 10, 60, 100}});
        e->loop(0, true);
        render(*e, kBeat);
        REQUIRE(e->tracks().track(0).soundingNote() == 60);
        if (way == 0) e->loop(0, false);
        if (way == 1) e->clock().setPlaying(false);
        if (way == 2) e->panic();
        if (way == 3) loop.setParam(Looper::PBars, 2.f);
        if (way == 4) loop.clear();
        render(*e, 3 * kBeat + 512);
        CHECK(e->tracks().track(0).soundingNote() == -1);
    }
}

TEST_CASE("a loop plays through the arpeggiator and is kept in a setup, not in a preset") {
    auto e = looping();
    Track& v = e->tracks().track(0);
    v.looper().setNotes({{0, 4 * kLoopTicks - 1, 60, 100}, {0, 4 * kLoopTicks - 1, 64, 100}, {0, 4 * kLoopTicks - 1, 67, 100}});
    v.arp().setParam(Arpeggiator::POn, 1.f);
    e->loop(0, true);
    std::set<int> notes;
    for (const auto& [at, note] : onsets(*e, 2 * kBeat)) notes.insert(note);
    CHECK(notes == std::set<int>{60, 64, 67});

    v.looper().setParam(Looper::PRecord, 1.f);
    auto f = makeEngine();
    REQUIRE(applySetup(*f, dumpSetup(*e)));
    CHECK(f->tracks().track(0).looper().notes() == v.looper().notes());
    CHECK(f->tracks().track(0).looper().on());
    CHECK_FALSE(f->tracks().track(0).looper().recording());
    const auto before = v.looper().notes();
    REQUIRE(applyPreset(v, dumpPreset(f->tracks().track(3))));
    CHECK(v.looper().notes() == before);
}

TEST_CASE("the loop takes no more notes than it can hold, and odd files are read safely") {
    Looper loop;
    for (int i = 0; i < Looper::kCapacity + 50; ++i) loop.add({i, 1, 60, 100});
    CHECK(loop.size() == Looper::kCapacity);
    CHECK(loop.add({0, 1, 60, 100}) == -1);
    auto e = makeEngine();
    REQUIRE(applySetup(*e, R"({"voices":1,"voice":[{"loop":{"on":1,"bars":99,"notes":[[1,2],7,[-5,1e99,500,0],["a",1,2,3]]}}]})"));
    CHECK(e->tracks().track(0).looper().size() == 2);
    render(*e, 48000);
    auto many = looping();
    std::vector<LoopNote> all;
    for (int i = 0; i < Looper::kCapacity; ++i) all.push_back({0, 100, static_cast<uint8_t>(i % 128), 100});
    many->tracks().track(0).looper().setNotes(all);
    many->loop(0, true);
    CHECK(peak(render(*many, 48000)) <= 1.f);
}

TEST_CASE("a chord is recorded on all the tracks that share it") {
    auto e = makeEngine();
    e->tracks().setTrackCount(3);
    e->tracks().setRouting(Routing::RoundRobin);
    e->record(1, true);
    render(*e, kBeat, {noteOnEvent(0, 60, 100), noteOnEvent(0, 64, 100), noteOnEvent(0, 67, 100)});
    render(*e, 256, {noteOffEvent(0, 60), noteOffEvent(0, 64), noteOffEvent(0, 67)});
    std::set<int> notes;
    for (int v = 0; v < 3; ++v) {
        REQUIRE(e->tracks().track(v).looper().size() == 1);
        notes.insert(e->tracks().track(v).looper().note(0).note);
    }
    CHECK(notes == std::set<int>{60, 64, 67});
}

TEST_CASE("the keyboard can follow the selected track") {
    auto e = makeEngine();
    e->tracks().setTrackCount(3);
    e->tracks().setRouting(Routing::Selected);
    render(*e, 256, {noteOnEvent(5, 60, 100), MidiEvent{0xE5, 127, 127}});
    CHECK(e->tracks().track(0).soundingNote() == 60);
    e->tracks().setSelected(2);
    render(*e, 256, {noteOnEvent(5, 69, 100)});
    CHECK(e->tracks().track(2).soundingNote() == 69);
    CHECK(e->tracks().track(1).soundingNote() == -1);
    render(*e, 256, {noteOffEvent(5, 60), noteOffEvent(5, 69)});
    CHECK(e->tracks().track(0).soundingNote() == -1);  // the key went up after the selection moved on
    CHECK(e->tracks().track(2).soundingNote() == -1);
    render(*e, 48000);
    e->tracks().setSelected(0);
    e->tracks().mixer().setMuted(2, true);
    CHECK(risingCrossings(leftOf(render(*e, 48000, {noteOnEvent(5, 69, 100)}))) == doctest::Approx(440).epsilon(0.01));
}

TEST_CASE("mute and solo") {
    auto e = makeEngine();
    e->tracks().setTrackCount(2);
    FinalMixer& mix = e->tracks().mixer();
    render(*e, 9600, {noteOnEvent(0, 60, 100), noteOnEvent(1, 60, 100)});
    const auto level = [&] {
        render(*e, 4800);
        return rms(render(*e, 9600));
    };
    mix.setTrackLevelDb(1, -20.f);
    const float both = level();
    mix.setSoloed(1, true);
    const float second = level();
    CHECK(second < 0.3f * both);
    CHECK(second > 0.001f);
    mix.setMuted(1, true);  // mute wins over solo
    CHECK(level() < 1.0e-4f);
    mix.setMuted(1, false);
    mix.setSoloed(1, false);
    CHECK(level() == doctest::Approx(both).epsilon(0.1));
    // The solo of a track that was taken away must not silence the rest.
    mix.setSoloed(1, true);
    e->tracks().setTrackCount(1);
    CHECK(level() > 0.5f * both);
}

TEST_CASE("the click sounds on every beat, and only while it is on") {
    auto e = makeEngine();
    CHECK(peak(render(*e, kBeat)) == 0.f);
    e->metronome().setOn(true);
    const auto x = leftOf(render(*e, 4 * kBeat));
    int clicks = 0;
    for (int beat = 0; beat < 4; ++beat) {
        const auto from = x.begin() + beat * kBeat;
        clicks += peak({from, from + 1000}) > 0.1f;
        CHECK(peak({from + 3000, from + kBeat - 200}) == 0.f);
    }
    CHECK(clicks == 4);
    e->clock().setPlaying(false);
    render(*e, 256);
    CHECK(peak(render(*e, 2 * kBeat)) == 0.f);
}

TEST_CASE("removing a track in the middle leaves the others as they were") {
    PresetStore s(SYNTH_PRESET_DIR, "/nonexistent");
    auto e = makeEngine();
    s.clear(*e);
    e->tracks().setTrackCount(4);
    const char* names[] = {"Acid 303", "Pluck", "Marimba", "Aurora"};
    for (int v = 0; v < 4; ++v) {
        REQUIRE(s.load(*e, v, names[v]) == PresetResult::Ok);
        e->tracks().mixer().setTrackLevelDb(v, -static_cast<float>(v));
        e->tracks().track(v).looper().setNotes({{v, 10, static_cast<uint8_t>(60 + v), 100}});
        e->tracks().track(v).label() = {std::string("Part ") + names[v], std::to_string(v)};
    }
    e->tracks().mixer().setMuted(3, true);
    e->tracks().track(3).filters().setParam(FilterBank::PLpCut, 777.f);
    const std::string last = dumpPreset(e->tracks().track(3));
    e->tracks().setSelected(2);
    s.removeTrack(*e, 1);
    CHECK(e->tracks().trackCount() == 3);
    CHECK(e->tracks().selectedIndex() == 1);
    CHECK(s.current(0) == "Acid 303");
    CHECK(s.current(1) == "Marimba");
    CHECK(s.current(2) == "Aurora");
    CHECK(dumpPreset(e->tracks().track(2)) == last);
    CHECK(s.edited(*e, 2));
    CHECK_FALSE(s.edited(*e, 1));
    CHECK(e->tracks().mixer().trackLevelDb(2) == -3.f);
    CHECK(e->tracks().mixer().muted(2));
    CHECK(e->tracks().track(2).looper().note(0).note == 63);
    e->tracks().setTrackCount(4);
    CHECK(s.current(3) == "Pluck");
    const char* moved[] = {"Part Acid 303", "Part Marimba", "Part Aurora", "Part Pluck"};
    for (int v = 0; v < 4; ++v) CHECK(e->tracks().track(v).label().name == moved[v]);
    CHECK(e->tracks().track(3).label().remark == "1");
    CHECK(e->tracks().track(3).looper().note(0).note == 61);
}

TEST_CASE("steps are recorded one after the other while the sequencer stands still") {
    auto e = makeEngine();
    e->clock().setPlaying(false);
    Sequencer& seq = e->tracks().track(0).seq();
    seq.setParam(Sequencer::PLength, 4.f);
    seq.setStep(1, {true, 33, 100, 0.9f});
    seq.setStep(2, {true, 34, 100, 0.9f});
    render(*e, 256, {noteOnEvent(0, 40, 100), noteOffEvent(0, 40)});
    CHECK_FALSE(seq.step(0).on);  // not recording yet
    e->recordSteps(0, true);
    CHECK(seq.cursor() == 0);
    render(*e, 256, {noteOnEvent(0, 60, 111)});
    render(*e, 48000, {noteOffEvent(0, 60), noteOnEvent(0, 62, 50)});
    CHECK(seq.cursor() == 2);
    seq.enterRest();
    render(*e, 256, {noteOffEvent(0, 62), noteOnEvent(0, 64, 70)});
    CHECK(seq.cursor() == 0);  // from the last step to the first
    CHECK(seq.step(0).on);
    CHECK(seq.step(0).note == 60);
    CHECK(seq.step(0).vel == 111);
    CHECK(seq.step(1).note == 62);
    CHECK(seq.step(1).gate == doctest::Approx(0.9f));  // step by step, the gate stays as it was set
    CHECK_FALSE(seq.step(2).on);
    CHECK(seq.step(3).note == 64);
    CHECK(e->tracks().track(0).soundingNote() == 64);  // and every key is heard
    e->recordSteps(0, false);
    render(*e, 256, {noteOffEvent(0, 64), noteOnEvent(0, 70, 70)});
    CHECK(seq.step(0).note == 60);
    seq.setParam(Sequencer::PLength, 1.f);  // a shorter pattern must not leave the cursor outside
    CHECK(seq.cursor() == 0);
}

TEST_CASE("while the sequencer plays, notes go to the nearest step and are heard once") {
    constexpr int kStep = kBeat / 4;
    auto e = makeEngine();
    Sequencer& seq = e->tracks().track(0).seq();
    e->recordSteps(0, true);
    CHECK(seq.on());
    render(*e, 2 * kStep + 1500);  // a little after step 3
    render(*e, kStep * 3 / 4, {noteOnEvent(0, 60, 90)});
    render(*e, 6 * kStep - 1500 - (2 * kStep + 1500 + kStep * 3 / 4), {noteOffEvent(0, 60)});
    // A little before step 7. It is heard now, and not again when the step arrives.
    render(*e, 32, {noteOnEvent(0, 67, 80)});
    render(*e, 256, {noteOffEvent(0, 67)});
    CHECK(onsets(*e, 2 * kStep).empty());
    CHECK(seq.step(2).on);
    CHECK(seq.step(2).note == 60);
    CHECK(seq.step(2).vel == 90);
    CHECK(seq.step(2).gate == doctest::Approx(0.75f).epsilon(0.03));
    CHECK(seq.step(6).on);
    CHECK(seq.step(6).note == 67);
    CHECK(seq.step(6).gate == doctest::Approx(0.1f));
    int on = 0;
    for (int i = 0; i < kSeqSteps; ++i) on += seq.step(i).on;
    CHECK(on == 2);
    e->recordSteps(0, false);
    CHECK(seq.on());
    render(*e, 16 * kStep - (8 * kStep - 1500 + 288));
    const auto heard = onsets(*e, 16 * kStep);
    REQUIRE(heard.size() == 2);  // from the next round on, both are played
    CHECK(heard[0].second == 60);
    CHECK(std::abs(heard[0].first - 2 * kStep) <= 64);
    CHECK(heard[1].second == 67);
    CHECK(std::abs(heard[1].first - 6 * kStep) <= 64);
}

TEST_CASE("a long note fills one whole step, and every order records where it plays") {
    constexpr int kStep = kBeat / 4;
    for (int order = 0; order < 4; ++order) {
        CAPTURE(order);
        auto e = makeEngine();
        Sequencer& seq = e->tracks().track(0).seq();
        seq.setParam(Sequencer::PLength, 8.f);
        seq.setParam(Sequencer::PDirection, static_cast<float>(order));
        e->recordSteps(0, true);
        render(*e, 3 * kStep + 1000);
        const int playing = seq.position();
        render(*e, 3 * kStep, {noteOnEvent(0, 55, 100)});
        render(*e, 256, {noteOffEvent(0, 55)});
        CHECK(seq.step(playing).on);
        CHECK(seq.step(playing).note == 55);
        CHECK(seq.step(playing).gate == 1.f);
    }
}

TEST_CASE("recording steps takes all keys, and nothing hangs when it ends") {
    for (const Routing routing : {Routing::ByChannel, Routing::RoundRobin, Routing::Layered, Routing::Selected}) {
        CAPTURE(static_cast<int>(routing));
        auto e = makeEngine();
        e->clock().setPlaying(false);
        e->tracks().setTrackCount(3);
        e->tracks().setRouting(routing);
        e->recordSteps(1, true);
        CHECK(e->tracks().selectedIndex() == 1);
        render(*e, 256);
        render(*e, 256, {noteOnEvent(0, 60, 100)});
        render(*e, 256, {noteOffEvent(0, 60)});
        render(*e, 256, {noteOnEvent(0, 62, 100)});
        CHECK(e->tracks().track(1).seq().step(0).note == 60);
        CHECK(e->tracks().track(1).seq().step(1).note == 62);
        CHECK_FALSE(e->tracks().track(0).seq().step(0).on);
        e->recordSteps(1, false);
        render(*e, 256);
        render(*e, 256, {noteOffEvent(0, 62)});
        for (int v = 0; v < 3; ++v) CHECK(e->tracks().track(v).soundingNote() == -1);
        e->recordSteps(1, true);
        e->tracks().setSelected(2);
        CHECK_FALSE(e->tracks().track(1).seq().recording());
    }
}

TEST_CASE("a sequence plays through the arpeggiator as chords") {
    constexpr int kStep = kBeat / 4;
    auto e = makeEngine();
    Track& v = e->tracks().track(0);
    v.seq().setParam(Sequencer::PLength, 2.f);
    v.seq().setParam(Sequencer::PRate, 0.f);  // quarter notes, with four notes of the arpeggio in each
    v.seq().setStep(0, {true, 60, 100, 0.2f});  // the short gate doesn't cut the arpeggio off
    v.seq().setParam(Sequencer::POn, 1.f);
    v.arp().setParam(Arpeggiator::POn, 1.f);
    v.arp().setParam(Arpeggiator::PChord, 2.f);
    const auto play = [&](int steps) {
        e->clock().restart();
        std::vector<int> notes;
        render(*e, kStep / 4);
        for (int i = 0; i < steps; ++i) {
            notes.push_back(v.soundingNote());
            render(*e, kStep);
        }
        return notes;
    };
    CHECK(play(9) == std::vector<int>{60, 64, 67, 60, -1, -1, -1, -1, 60});  // a rest stays a rest
    v.seq().setStep(1, {true, 65, 100, 0.5f});
    CHECK(play(8) == std::vector<int>{60, 64, 67, 60, 65, 69, 72, 65});  // each step starts from its own first note
    v.seq().setParam(Sequencer::PRate, 4.f);  // steps as short as the arpeggio's: it runs on across them
    CHECK(play(6) == std::vector<int>{60, 69, 67, 65, 64, 72});
}
