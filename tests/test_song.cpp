// SPDX-License-Identifier: GPL-3.0-or-later
// The timeline: blocks of loops and sequencer patterns, one lane for each track.
#include "control/targets.h"
#include "doctest.h"
#include "engine/wav_writer.h"
#include "helpers.h"
#include "presets/preset_store.h"
#include "tape/recorder.h"

#include <atomic>
#include <set>
#include <thread>

using namespace synth;
using namespace test;

namespace {
constexpr int kBar = 48000;  // at 240 BPM
constexpr int kNoteTicks = kLoopTicks / 2;

/// An engine at 240 BPM that stands still, with short clean notes.
std::unique_ptr<AudioEngine> songEngine(int tracks = 1) {
    auto e = makeEngine();
    e->clock().setPlaying(false);
    e->clock().setBpm(240.f);
    e->tracks().setTrackCount(tracks);
    for (int t = 0; t < tracks; ++t) {
        Track& v = e->tracks().track(t);
        v.osc().setParam(Oscillator::PWave, 0.f);
        v.env().setParam(Envelope::PAttack, 0.001f);
        v.env().setParam(Envelope::PSustain, 1.f);
        v.env().setParam(Envelope::PRelease, 0.005f);
    }
    render(*e, 256);
    return e;
}
/// Put one note on the first beat of a loop.
void fill(Track& v, int slot, int note, int bars = 0, int length = kNoteTicks) {
    v.looper().setLength(slot, bars, 0);
    v.looper().setNotes(slot, {{0, length, static_cast<uint8_t>(note), 100}});
}
/// What a track plays shortly after the start of each bar, or -1.
std::vector<int> heard(AudioEngine& e, int track, int bars) {
    std::vector<int> notes;
    for (int b = 0; b < bars; ++b) {
        render(e, 2048);
        notes.push_back(e.tracks().track(track).soundingNote());
        render(e, kBar - 2048);
    }
    return notes;
}
}  // namespace

TEST_CASE("blocks keep their order, stay apart and stay inside the song") {
    SongBlocks lane;
    lane = *withBlock(lane, {4, 2, 0});
    lane = *withBlock(lane, {0, 4, 1});
    CHECK(lane == SongBlocks{{0, 4, 1}, {4, 2, 0}});
    CHECK_FALSE(withBlock(lane, {3, 1, 0}));
    CHECK_FALSE(withBlock(lane, {5, 9, 0}));
    CHECK_FALSE(withBlock(lane, {kSongBars - 1, 2, 0}));
    CHECK_FALSE(withBlock(lane, {-1, 1, 0}));
    CHECK_FALSE(withBlock(lane, {9, 0, 0}));
    CHECK(freeBars(lane, 5) == 0);
    CHECK(freeBars(lane, 6) == kSongBars - 6);
    CHECK(blockAt(lane, 5) == SongBlock{4, 2, 0});
    CHECK(without(lane, {4, 2, 0}).size() == 1);
    CHECK(sanitizedLane({{3, 5000, 2}, {1, 4, 0}, {-3, 1, 0}, {0, 2, 99}, {0, 2, 8}}) == SongBlocks{{0, 2, 8}, {3, kSongBars - 3, 2}});

    SongLane play;
    play.set(lane);
    CHECK(play.blocks() == lane);
    CHECK(play.end() == 6);
    CHECK(play.at(0.0).source == 1);
    CHECK(play.at(16.0 - 1.0e-9).source == 0);  // a hair before the bar line is the bar line
    CHECK(play.at(15.9).until == 16.0);
    CHECK(play.at(24.0).source == -1);
}

TEST_CASE("a song plays the blocks of each track in time, and stops at its end") {
    auto e = songEngine(2);
    Track& a = e->tracks().track(0);
    fill(a, 0, 60);
    fill(a, 1, 64);
    fill(e->tracks().track(1), 0, 48);
    e->song().lane(0).set({{0, 2, 0}, {3, 1, 1}, {4, 1, 0}});
    e->song().lane(1).set({{2, 2, 0}});
    CHECK(e->song().end(2) == 5);
    CHECK(e->song().end(1) == 5);
    a.looper().setParam(Looper::POn, 0.f);  // its own switch doesn't matter now
    e->song().setOn(true);
    e->clock().setPlaying(true);
    std::vector<int> first, second;
    for (int b = 0; b < 5; ++b) {
        render(*e, 2048);
        first.push_back(a.soundingNote());
        second.push_back(e->tracks().track(1).soundingNote());
        render(*e, kBar - 2048);
    }
    CHECK(first == std::vector<int>{60, 60, -1, 64, 60});
    CHECK(second == std::vector<int>{-1, -1, 48, 48, -1});
    render(*e, 512);
    CHECK_FALSE(e->clock().playing());
    CHECK(e->clock().position() < 0.0);
    render(*e, 4800);
    CHECK(peak(render(*e, kBar)) < 1.0e-4f);

    // Changing a loop changes it everywhere.
    fill(a, 0, 72);
    e->clock().setPlaying(true);
    CHECK(heard(*e, 0, 5) == std::vector<int>{72, 72, -1, 64, 72});
}

TEST_CASE("a block begins at the start of its loop, repeats it, and cuts it off at its end") {
    auto e = songEngine();
    Track& v = e->tracks().track(0);
    // Two bars with a note in each. The second one is long.
    v.looper().setLength(2, 1, 0);
    v.looper().setNotes(2, {{0, kNoteTicks, 60, 100}, {4 * kLoopTicks, 8 * kLoopTicks, 67, 100}});
    e->song().lane(0).set({{1, 5, 2}, {7, 2, 2}});
    e->song().setOn(true);
    e->clock().setPlaying(true);
    CHECK(heard(*e, 0, 6) == std::vector<int>{-1, 60, 67, 60, 67, 60});
    render(*e, 2048);
    CHECK(v.soundingNote() == -1);
    render(*e, kBar - 2048);
    render(*e, kBar);
    render(*e, kBar - 512);
    CHECK(v.soundingNote() == 67);  // up to the last moment
    render(*e, 1024);
    CHECK(v.soundingNote() == -1);
}

TEST_CASE("notes of a song start on their exact sample, however audio is cut into blocks") {
    const auto play = [](int size) {
        auto e = songEngine();
        fill(e->tracks().track(0), 0, 60);
        fill(e->tracks().track(0), 1, 67);
        e->song().lane(0).set({{0, 1, 0}, {1, 1, 1}, {2, 1, 0}});
        e->song().setOn(true);
        e->clock().setPlaying(true);
        std::vector<float> all;
        while (all.size() < 2u * 3 * kBar) {
            std::vector<float> out(static_cast<std::size_t>(size) * 2);
            e->process(out.data(), size, nullptr, 0);
            all.insert(all.end(), out.begin(), out.end());
        }
        all.resize(2u * 3 * kBar);
        return all;
    };
    const auto a = play(256), b = play(173);
    float difference = 0.f;
    for (std::size_t i = 0; i < a.size(); ++i) difference = std::max(difference, std::fabs(a[i] - b[i]));
    CHECK(difference < 0.06f);  // a sample or two, from rounding
    std::size_t first = 2 * kBar;
    while (first < a.size() && std::fabs(a[first]) < 1.0e-4f) ++first;
    CHECK(first / 2 - kBar < 48);
}

TEST_CASE("the sequencer can be a block, and begins at step 1 there") {
    auto e = songEngine();
    Track& v = e->tracks().track(0);
    v.seq().setParam(Sequencer::PRate, 0.f);
    v.seq().setParam(Sequencer::PLength, 8.f);  // two bars
    v.seq().setStep(0, {true, 60, 100, 0.5f});
    v.seq().setStep(4, {true, 65, 100, 0.5f});
    fill(v, 0, 72);
    e->song().lane(0).set({{0, 1, 0}, {1, 3, kSongSequencer}, {5, 1, kSongSequencer}});
    e->song().setOn(true);
    e->clock().setPlaying(true);
    CHECK(heard(*e, 0, 6) == std::vector<int>{72, 60, 65, 60, -1, 60});
    CHECK_FALSE(v.seq().on());
}

TEST_CASE("a song can start over, start in the middle, and go somewhere else") {
    auto e = songEngine();
    Track& v = e->tracks().track(0);
    for (int k = 0; k < 4; ++k) fill(v, k, 60 + k);
    e->song().lane(0).set({{0, 1, 0}, {1, 1, 1}, {2, 1, 2}, {3, 1, 3}});
    e->song().setOn(true);
    e->song().setRepeats(true);
    e->song().setStartBar(2);
    render(*e, 256);
    e->clock().setPlaying(true);
    CHECK(heard(*e, 0, 7) == std::vector<int>{62, 63, 60, 61, 62, 63, 60});
    e->clock().playFrom(4.0);
    CHECK(heard(*e, 0, 2) == std::vector<int>{61, 62});
    e->song().setRepeats(false);
    e->clock().playFrom(12.0);
    CHECK(heard(*e, 0, 2) == std::vector<int>{63, -1});
    CHECK_FALSE(e->clock().playing());
    // With the song off, Play begins at bar 1 and the loop plays by its own switch.
    e->song().setOn(false);
    v.looper().select(3);
    e->loop(0, true);
    CHECK(heard(*e, 0, 3) == std::vector<int>{63, 63, 63});
}

TEST_CASE("the song can change while it plays, and nothing hangs") {
    auto e = songEngine();
    Track& v = e->tracks().track(0);
    fill(v, 0, 60, 0, 4 * kLoopTicks);
    fill(v, 1, 67, 0, 4 * kLoopTicks);
    e->song().lane(0).set({{0, 8, 0}});
    e->song().setOn(true);
    e->clock().setPlaying(true);
    render(*e, kBar / 2);
    CHECK(v.soundingNote() == 60);
    e->song().lane(0).set({{0, 8, 1}});
    render(*e, kBar);
    CHECK(v.soundingNote() == 67);
    e->song().lane(0).set({{6, 2, 0}});
    render(*e, 512);
    CHECK(v.soundingNote() == -1);
    e->song().lane(0).set({{0, 8, 0}});
    render(*e, kBar);
    CHECK(v.soundingNote() == 60);
    e->song().setOn(false);
    render(*e, 512);
    CHECK(v.soundingNote() == -1);
    // A block that gets longer while it plays goes on.
    e->song().setOn(true);
    fill(v, 0, 60);
    e->song().lane(0).set({{0, 1, 0}, {9, 1, 1}});
    e->clock().playFrom(0.0);
    render(*e, kBar / 2);
    e->song().lane(0).set({{0, 4, 0}, {9, 1, 1}});
    render(*e, kBar / 2);
    CHECK(heard(*e, 0, 4) == std::vector<int>{60, 60, 60, -1});
    e->song().lane(0).set({{0, 1, 0}});  // the end is behind us now
    render(*e, 512);
    CHECK_FALSE(e->clock().playing());
}

TEST_CASE("a loop can be 64 bars long and hold two thousand notes") {
    auto e = songEngine();
    Track& v = e->tracks().track(0);
    v.looper().setParam(Looper::PBars, static_cast<float>(kLoopBarCount - 1));
    CHECK(v.looper().beats() == 256.0);
    std::vector<LoopNote> notes;
    for (int i = 0; i < Looper::kCapacity; ++i) notes.push_back({i * 64 * 4 * kLoopTicks / Looper::kCapacity, 30, static_cast<uint8_t>(30 + i % 60), 100});
    notes.back() = {63 * 4 * kLoopTicks + 3 * kLoopTicks, 200 * kLoopTicks, 99, 77};
    v.looper().setNotes(notes);
    CHECK(v.looper().notes() == notes);
    e->loop(0, true);
    e->clock().playFrom(4.0 * 63);
    std::set<int> played;
    for (int k = 0; k < kBar / 256; ++k) {
        render(*e, 256);
        played.insert(v.soundingNote());
    }
    CHECK(played.count(99) == 1);
    CHECK(played.size() > 20);
}

TEST_CASE("each track keeps eight loops apart") {
    auto e = songEngine();
    Looper& loop = e->tracks().track(0).looper();
    loop.setParam(Looper::PBars, 3.f);
    loop.setParam(Looper::PQuantize, 0.f);
    loop.add({0, 10, 60, 100});
    loop.select(4);
    CHECK(loop.size() == 0);
    CHECK(loop.choice(Looper::PBars) == 1);
    CHECK(loop.barsChoice(0) == 3);
    loop.add({5, 10, 61, 100});
    loop.select(0);
    CHECK(loop.choice(Looper::PBars) == 3);
    CHECK(loop.choice(Looper::PQuantize) == 0);
    CHECK(loop.note(0).note == 60);
    CHECK(loop.note(4, 0).note == 61);
    CHECK(loop.barsChoice(4) == 1);

    // While one plays, choosing another one goes over to it and lets go of what sounded.
    fill(e->tracks().track(0), 0, 60, 0, 4 * kLoopTicks);
    fill(e->tracks().track(0), 4, 67, 0, 4 * kLoopTicks);
    e->loop(0, true);
    render(*e, 4800);
    CHECK(e->tracks().track(0).soundingNote() == 60);
    loop.select(4);
    render(*e, kBar);
    CHECK(e->tracks().track(0).soundingNote() == 67);
}

TEST_CASE("a loop recorded in the song lines up with its block") {
    auto e = songEngine();
    Track& v = e->tracks().track(0);
    v.looper().setParam(Looper::PBars, 1.f);
    v.looper().setParam(Looper::PQuantize, 0.f);
    e->song().lane(0).set({{1, 6, 0}});
    e->song().setOn(true);
    e->tracks().setRecording(0, true);
    e->clock().setPlaying(true);
    render(*e, kBar + 12000);  // the second beat of the block
    render(*e, 6000, {noteOnEvent(0, 60, 100)});
    render(*e, 256, {noteOffEvent(0, 60)});
    REQUIRE(v.looper().size() == 1);
    CHECK(std::abs(v.looper().note(0).start - kLoopTicks) <= 6);
    render(*e, 3 * kBar + 12000 + 2048 - (kBar + 12000 + 6256));  // two bars later it comes back
    CHECK(v.soundingNote() == 60);
}

TEST_CASE("recording the song starts at bar 1 and stops after the last echo") {
    TempDir folder("song");
    auto e = songEngine();
    Recorder tape;
    e->attach(&tape);
    tape.setMixFormat({true, false, 32, folder.path().string()});
    Track& v = e->tracks().track(0);
    fill(v, 0, 60);
    v.delay().setParam(0, 1.f);
    v.delay().setParam(DelayFx::PMix, 0.5f);
    e->song().lane(0).set({{0, 2, 0}});
    e->song().setRepeats(true);  // not while it is recorded
    e->song().setStartBar(1);
    e->recordSong(true);
    CHECK(e->recordingSong());
    int frames = 0;
    while (e->recordingSong() && frames < 40 * kBar) {
        render(*e, 4800);
        frames += 4800;
        tape.settle();
    }
    CHECK_FALSE(e->recordingSong());
    CHECK_FALSE(tape.recordingMix());
    CHECK_FALSE(e->clock().playing());
    render(*e, 256);
    tape.settle();
    const auto files = listRecordings(folder.path(), ".wav");
    REQUIRE(files.size() == 1);
    auto wav = WavReader::open(files[0].path);
    REQUIRE(wav);
    CHECK(wav->frames() > static_cast<uint64_t>(2 * kBar + 10000));  // with its echoes
    CHECK(wav->frames() < static_cast<uint64_t>(12 * kBar));
    std::vector<float> x(static_cast<std::size_t>(2 * wav->frames()));
    wav->read(x);
    CHECK(peak(std::vector<float>(x.begin(), x.begin() + 4800)) > 0.05f);                                     // from the first note
    CHECK(peak(std::vector<float>(x.end() - 2 * 4800, x.end())) < 1.0e-3f);
    // Stopping by hand ends both.
    e->recordSong(true);
    render(*e, 4800);
    e->recordSong(false);
    CHECK_FALSE(tape.recordingMix());
    CHECK_FALSE(e->clock().playing());
    e->attach(nullptr);
}

TEST_CASE("setups keep the song and all loops, and tracks take their lanes along") {
    const TempDir user("songs");
    PresetStore s(SYNTH_PRESET_DIR, user.path());
    auto e = makeEngine();
    s.clear(*e);
    e->tracks().setTrackCount(3);
    for (int t = 0; t < 3; ++t) {
        Track& v = e->tracks().track(t);
        fill(v, 0, 40 + t);
        fill(v, 5, 50 + t, 6);
        v.looper().select(t);
        e->song().lane(t).set({{t, 2, 0}, {t + 4, 1, 5}});
    }
    e->song().setOn(true);
    e->song().setRepeats(true);
    const std::string before = dumpSetup(*e);
    REQUIRE(s.saveSetup(*e, "Song", false) == PresetResult::Ok);
    s.clear(*e);
    CHECK_FALSE(e->song().on());
    CHECK(e->song().end(8) == 0);
    CHECK(e->tracks().track(1).looper().size(5) == 0);
    REQUIRE(s.loadSetup(*e, "Song") == PresetResult::Ok);
    CHECK(dumpSetup(*e) == before);
    CHECK(e->song().on());
    CHECK(e->tracks().track(2).looper().slot() == 2);
    CHECK(e->tracks().track(2).looper().note(5, 0).note == 52);
    CHECK(e->tracks().track(2).looper().barsChoice(5) == 6);

    s.removeTrack(*e, 0);
    CHECK(e->song().lane(0).blocks() == SongBlocks{{1, 2, 0}, {5, 1, 5}});
    CHECK(e->song().lane(1).blocks() == SongBlocks{{2, 2, 0}, {6, 1, 5}});
    CHECK(e->tracks().track(0).looper().note(5, 0).note == 51);
    CHECK(e->song().lane(2).blocks() == SongBlocks{{0, 2, 0}, {4, 1, 5}});  // where the removed one waits
    CHECK(e->song().end(2) == 7);

    REQUIRE(applySetup(*e, R"({"name":"odd","voices":2,"song":{"on":1,"tracks":[[[0,1],"x",[2,-4,3],[2,9,99],[1e99,1,0]],7]},"voice":[{"loop":{"slot":"Z","others":{"B":{"bars":44,"notes":[[1,2,3,4],5]},"C":7}}}]})"));
    CHECK(e->song().lane(0).blocks().size() == 2);
    CHECK(e->tracks().track(0).looper().slot() == 0);
    CHECK(e->tracks().track(0).looper().size(1) == 1);
    CHECK(e->tracks().track(0).looper().barsChoice(1) == kLoopBarCount - 1);
}

TEST_CASE("a full song needs no memory while it plays") {
    auto e = songEngine(8);
    for (int t = 0; t < 8; ++t) {
        Track& v = e->tracks().track(t);
        SongBlocks lane;
        for (int k = 0; k < kLoopSlots; ++k) {
            std::vector<LoopNote> notes;
            for (int i = 0; i < 500; ++i) notes.push_back({i * 3, 60, static_cast<uint8_t>(30 + (i * 7 + t) % 60), 90});
            v.looper().setLength(k, 0, 0);
            v.looper().setNotes(k, notes);
        }
        for (int b = 0; b < 100; ++b) lane.push_back({b, 1, b % (kSongSequencer + 1)});
        e->song().lane(t).set(lane);
        v.notes().setParam(NoteSettings::PNotes, 4.f);
        v.seq().setStep(0, {true, 60, 100, 1.f});
    }
    e->song().setOn(true);
    e->song().setRepeats(true);
    e->clock().setPlaying(true);
    std::vector<float> out(512);
    e->process(out.data(), 256, nullptr, 0);
    trappedAllocations = 0;
    float loudest = 0.f;
    for (int i = 0; i < 1500; ++i) {
        if (i % 300 == 150) e->clock().playFrom(4.0 * 99 + 3.9);  // over the end
        allocationTrap = true;
        e->process(out.data(), 256, nullptr, 0);
        allocationTrap = false;
        loudest = std::max(loudest, peak(out));
    }
    CHECK(trappedAllocations == 0);
    CHECK(loudest > 0.05f);
    CHECK(loudest <= 1.f);
}

TEST_CASE("the panel may change the song and the loops at any moment while they play") {
    auto e = songEngine(2);
    e->song().setOn(true);
    e->song().setRepeats(true);
    e->song().lane(1).set({{0, 4, 0}});
    e->clock().setPlaying(true);
    std::atomic<bool> done{false};
    std::thread panel([&] {
        for (int i = 0; !done; ++i) {
            Track& v = e->tracks().track(i & 1);
            v.looper().select(i % kLoopSlots);
            fill(v, (i + 3) % kLoopSlots, 40 + i % 40, i % 3);
            e->song().lane(i & 1).set({{i % 3, 1 + i % 2, i % 9}, {5, 1, (i + 1) % 9}});
            if (i % 50 == 0) e->clock().playFrom(i % 20);
            if (i % 70 == 0) e->song().setOn(i % 140 == 0);
        }
    });
    float loudest = 0.f;
    for (int k = 0; k < (kSlowBuild ? 60 : 300); ++k) loudest = std::max(loudest, peak(render(*e, 1024)));
    done = true;
    panel.join();
    CHECK(loudest <= 1.f);
    e->clock().setPlaying(false);
    render(*e, kBar);
    CHECK(peak(render(*e, 512)) < 1.0e-3f);
}
