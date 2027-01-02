// SPDX-License-Identifier: GPL-3.0-or-later
// What changes by itself while a song plays: the shapes of blocks and the faders' keyframes. And the song's own buttons.
#include "control/controllers.h"
#include "doctest.h"
#include "helpers.h"
#include "presets/preset_store.h"

#include <array>
#include <atomic>
#include <map>
#include <thread>

using namespace synth;
using namespace test;

namespace {
constexpr int kBar = 48000;  // at 240 BPM
constexpr int kBlock = 480;

/// An engine at 240 BPM that stands still. Each track has a loop with one note as long as its bar, an even sine.
std::unique_ptr<AudioEngine> drone(int tracks = 1, int bars = 4) {
    auto e = makeEngine();
    e->clock().setPlaying(false);
    e->clock().setBpm(240.f);
    e->tracks().setTrackCount(tracks);
    for (int t = 0; t < tracks; ++t) {
        Track& v = e->tracks().track(t);
        v.osc().setParam(Oscillator::PWave, 0.f);
        v.env().setParam(Envelope::PAttack, 0.001f);
        v.env().setParam(Envelope::PSustain, 1.f);
        v.env().setParam(Envelope::PRelease, 0.05f);
        v.looper().setLength(0, 0, 0);
        v.looper().setNotes(0, {{0, 4 * kLoopTicks, 69, 100}});
        e->song().lane(t).set({{0, bars, 0}});
    }
    e->song().setOn(true);
    render(*e, 256);
    return e;
}

/// The level at the end of each quarter of a bar, after starting the song.
std::vector<float> levels(AudioEngine& e, int quarters, bool left = true) {
    std::vector<float> out;
    for (int i = 0; i < quarters; ++i) {
        render(e, kBar / 4 - kBlock);
        const std::vector<float> x = render(e, kBlock);
        float p = 0.f;
        for (std::size_t k = left ? 0 : 1; k < x.size(); k += 2) p = std::max(p, std::fabs(x[k]));
        out.push_back(p);
    }
    return out;
}
}  // namespace

TEST_CASE("shapes of blocks are kept inside the block and survive being packed") {
    CHECK(sanitizedShape({}, 4) == ClipShape{});
    const ClipShape wild{5000, 5000, 99.f, -7.f, 7.f, std::nanf(""), 0.333f};
    const ClipShape tame = sanitizedShape(wild, 2);
    CHECK(tame.fadeIn == 32);
    CHECK(tame.fadeOut == 0);  // there is no room left for it
    CHECK(tame.levelDb == kClipMostDb);
    CHECK(tame.filterFrom == -1.f);
    CHECK(tame.filterTo == 1.f);
    CHECK(tame.panFrom == 0.f);
    for (const ClipShape& s : {tame, ClipShape{}, sanitizedShape({3, 7, -29.75f, 0.5f, -0.5f, -1.f, 0.02f}, 1), sanitizedShape({15984, 0, 0.f, 0.f, 0.f, 0.f, 0.f}, 999)})
        CHECK(unpackedShape(packedShape(s)) == s);
    // A lane gives back what it got, and a block that gets shorter takes its fades along.
    SongLane lane;
    const SongBlock block{2, 4, 1, {16, 32, -6.f, 0.f, 0.5f, 0.f, 0.f}};
    lane.set({block});
    CHECK(lane.blocks() == SongBlocks{block});
    lane.set({{2, 1, 1, block.shape}});
    CHECK(lane.blocks()[0].shape.fadeIn == 16);
    CHECK(lane.blocks()[0].shape.fadeOut == 0);
}

TEST_CASE("a block fades in and out, and is as loud as it should be") {
    auto e = drone();
    e->playSong(true);
    const std::vector<float> plain = levels(*e, 16);
    for (const float p : plain) CHECK(p == doctest::Approx(plain[4]).epsilon(0.03));
    e->stopSong();
    render(*e, kBar);

    e->song().lane(0).set({{0, 4, 0, {16, 16, -6.f, 0.f, 0.f, 0.f, 0.f}}});
    e->playSong(true);
    const std::vector<float> faded = levels(*e, 16);
    const float full = plain[4] * dbToLin(-6.f);
    for (int q = 0; q < 16; ++q) {
        const float into = static_cast<float>(q + 1) / 4.f, left = 4.f - into;
        const float wanted = full * fadeGain(into) * fadeGain(left + 0.01f);
        CAPTURE(q);
        CHECK(faded[static_cast<std::size_t>(q)] == doctest::Approx(wanted).epsilon(0.06).scale(0.05));
    }
}

TEST_CASE("after a fade nothing pops up again, and keys are as loud as ever") {
    auto e = drone();
    Track& v = e->tracks().track(0);
    v.env().setParam(Envelope::PRelease, 1.5f);
    e->song().lane(0).set({{0, 1, 0, {0, 16, 0.f, 0.f, 0.f, 0.f, 0.f}}, {6, 1, 0}});
    e->playSong(true);
    render(*e, kBar);
    const std::vector<float> tail = render(*e, kBar / 2);  // the note still fades out, at the level of the block's end
    CHECK(v.active());
    CHECK(peak(tail) < 0.01f);
    // A key that is pressed now has nothing to do with it.
    const std::vector<float> key = render(*e, kBar / 2, {noteOnEvent(0, 69, 100)});
    CHECK(peak(key) > 0.1f);
    CHECK(biggestStep(leftOf(key)) < 0.05f);
}

TEST_CASE("a block without a shape sounds exactly as before, and one that starts softly has no click") {
    auto a = drone(), b = drone();
    b->song().lane(0).set({{0, 4, 0, {0, 0, 0.f, 0.f, 0.f, 0.f, 0.f}}});
    a->playSong(true);
    b->playSong(true);
    CHECK(render(*a, 2 * kBar) == render(*b, 2 * kBar));
    auto c = drone();
    c->song().lane(0).set({{0, 4, 0, {32, 0, 0.f, 0.f, 0.f, 0.f, 0.f}}});
    c->playSong(true);
    CHECK(peak(render(*c, 2400)) < 0.002f);
}

TEST_CASE("the filter of a block closes, and its pan goes across") {
    auto e = drone();
    e->tracks().track(0).osc().setParam(Oscillator::PWave, 1.f);  // a saw has highs to lose
    const auto highs = [](const std::vector<float>& x) { return biggestStep(leftOf(x)) / std::max(1.0e-6f, peak(x)); };
    e->song().lane(0).set({{0, 4, 0, {0, 0, 0.f, 0.f, -1.f, 0.f, 0.f}}});
    e->playSong(true);
    render(*e, 4800);
    const float bright = highs(render(*e, 4800));
    render(*e, 3 * kBar + kBar / 2);
    const float dark = highs(render(*e, 4800));
    CHECK(dark < 0.4f * bright);

    e->stopSong();
    render(*e, kBar);
    e->tracks().track(0).osc().setParam(Oscillator::PWave, 0.f);
    e->song().lane(0).set({{0, 4, 0, {0, 0, 0.f, 0.f, 0.f, -1.f, 1.f}}});
    e->playSong(true);
    const std::vector<float> start = render(*e, 4800), middle = (render(*e, 4 * kBar - 9600), render(*e, 4800));
    const auto side = [](const std::vector<float>& x, std::size_t which) {
        float p = 0.f;
        for (std::size_t i = which; i < x.size(); i += 2) p = std::max(p, std::fabs(x[i]));
        return p;
    };
    CHECK(side(start, 0) > 4.f * side(start, 1));
    CHECK(side(middle, 1) > 4.f * side(middle, 0));
    for (const float x : middle) CHECK(std::isfinite(x));
}

TEST_CASE("keyframes: order, limits, and the line between them") {
    const FaderKeys keys = sanitizedKeys({{32, -12.f}, {0, 0.f}, {32, -6.04f}, {-5, 1.f}, {64, 99.f}, {80, std::nanf("")}});
    CHECK(keys == FaderKeys{{0, 0.f}, {32, -6.f}, {64, kMaxMixDb}});
    CHECK_FALSE(levelAt({}, 3.0));
    CHECK(levelAt(keys, -1.0) == 0.f);
    CHECK(*levelAt(keys, 4.0) == doctest::Approx(-3.f));
    CHECK(levelAt(keys, 8.0) == -6.f);
    CHECK(levelAt(keys, 1000.0) == kMaxMixDb);
    FaderCurve curve;
    CHECK(curve.empty());
    curve.set(keys);
    CHECK(curve.keys() == keys);
    for (double beat = 0.0; beat < 20.0; beat += 0.37) CHECK(*curve.at(beat) == doctest::Approx(*levelAt(keys, beat)).epsilon(1e-4));
    CHECK(withoutKey(keys, 32).size() == 2);
    CHECK(hasKey(withKey(keys, {5, 1.f}), 5));
    FaderKeys many;
    for (int i = 0; i < 2000; ++i) many.push_back({i, 0.f});
    CHECK(sanitizedKeys(many).size() == kMostFaderKeys);
}

TEST_CASE("a recorded move needs few keyframes, and leaves what was there before and after it") {
    FaderKeys moved;
    for (int i = 0; i <= 40; ++i) moved.push_back({100 + i, -0.5f * static_cast<float>(i)});  // a steady pull
    const FaderKeys fresh = withMove({}, moved, 3.f);
    CHECK(fresh == FaderKeys{{99, 3.f}, {100, 0.f}, {140, -20.f}});
    const FaderKeys old{{0, -10.f}, {120, -40.f}, {200, 0.f}};
    const FaderKeys both = withMove(old, moved, 0.f);
    CHECK_FALSE(hasKey(both, 120));  // it was moved over
    for (const double at : {0.0, 50.0, 99.0, 144.0, 170.0, 200.0, 300.0}) CHECK(*levelAt(both, at / 4.0) == doctest::Approx(*levelAt(old, at / 4.0)).epsilon(0.02));
    for (const double at : {100.0, 120.0, 140.0}) CHECK(*levelAt(both, at / 4.0) == doctest::Approx(*levelAt(moved, at / 4.0)).epsilon(0.02));
    CHECK(withMove(old, {}, 0.f) == old);
}

TEST_CASE("faders follow their keyframes while the song plays, and are free otherwise") {
    auto e = drone(2);
    FinalMixer& mix = e->tracks().mixer();
    mix.setTrackLevelDb(1, -3.f);
    e->song().fader(0).set({{0, 0.f}, {32, -24.f}});
    e->song().fader(kMasterFader).set({{32, 0.f}, {48, kSilentDb}});
    e->playSong(true);
    render(*e, kBar);
    CHECK(mix.trackLevelDb(0) == doctest::Approx(-12.f).epsilon(0.02));
    CHECK(mix.trackLevelDb(1) == -3.f);  // it has none
    mix.setTrackLevelDb(0, 5.f);         // a hand on it changes nothing for long
    render(*e, 512);
    CHECK(mix.trackLevelDb(0) < -11.f);
    render(*e, 2 * kBar);
    CHECK(mix.masterDb() == doctest::Approx(kSilentDb));
    CHECK(peak(render(*e, 4800)) < 1.0e-3f);
    // While it stands still, they show the place of the marker, and can be moved before a keyframe is made.
    e->stopSong();
    render(*e, kBar);
    CHECK(mix.trackLevelDb(0) == 0.f);
    e->seekSong(4.0);
    render(*e, 256);
    CHECK(mix.trackLevelDb(0) == doctest::Approx(-12.f));
    mix.setTrackLevelDb(0, 2.f);
    render(*e, 4800);
    CHECK(mix.trackLevelDb(0) == 2.f);
    // With the song off, they belong to the hands.
    e->song().setOn(false);
    e->clock().setPlaying(true);
    mix.setTrackLevelDb(0, -1.f);
    render(*e, kBar);
    CHECK(mix.trackLevelDb(0) == -1.f);
}

TEST_CASE("a song that was faded out doesn't come back when it is over") {
    auto e = drone();
    Track& v = e->tracks().track(0);
    v.reverb().setParam(0, 1.f);
    v.env().setParam(Envelope::PRelease, 1.f);
    e->song().fader(kMasterFader).set({{0, 0.f}, {48, 0.f}, {64, kSilentDb}});
    e->playSong(true);
    render(*e, 4 * kBar - 4800);
    const std::vector<float> end = render(*e, 2 * kBar);
    CHECK_FALSE(e->clock().playing());
    CHECK(peak(end) < 0.02f);
    render(*e, 25 * kBar);
    CHECK(e->tracks().mixer().masterDb() == 0.f);  // ready to play again
}

TEST_CASE("while moves are recorded, a fader under a hand isn't pulled away") {
    auto e = drone(2);
    FinalMixer& mix = e->tracks().mixer();
    e->song().fader(0).set({{0, 0.f}});
    e->song().setRecordsFaders(true);
    e->playSong(true);
    render(*e, 4800);
    CHECK_FALSE(e->faderHeld(0));
    for (int i = 1; i <= 20; ++i) {
        mix.setTrackLevelDb(0, -0.5f * static_cast<float>(i));
        render(*e, 1024);
        CHECK(e->faderHeld(0));
        CHECK(mix.trackLevelDb(0) == -0.5f * static_cast<float>(i));
    }
    CHECK_FALSE(e->faderHeld(1));
    render(*e, kBar);  // let go
    CHECK_FALSE(e->faderHeld(0));
    CHECK(mix.trackLevelDb(0) == 0.f);
}

TEST_CASE("the song's buttons: play, pause, stop, and go somewhere") {
    auto e = drone(1, 8);
    Clock& clock = e->clock();
    e->song().setOn(false);
    e->playSong(true);
    CHECK(e->playingSong());
    render(*e, kBar + kBar / 2);
    CHECK(e->songPlace() == doctest::Approx(6.0).epsilon(0.01));
    e->playSong(false);  // pause
    render(*e, kBar);
    CHECK_FALSE(clock.playing());
    CHECK(e->songPlace() == doctest::Approx(6.0).epsilon(0.03));
    e->playSong(true);  // and go on
    render(*e, kBar / 2);
    CHECK(e->songPlace() == doctest::Approx(8.0).epsilon(0.03));
    const double began = e->song().start();
    e->stopSong();
    render(*e, 256);
    CHECK(e->songPlace() == began);  // where it began
    e->stopSong();
    CHECK(e->songPlace() == 0.0);
    e->seekSong(12.0);
    CHECK_FALSE(clock.playing());
    e->playSong(true);
    render(*e, 2048);
    e->seekSong(20.0);
    render(*e, 2048);
    CHECK(e->songPlace() == doctest::Approx(20.0).epsilon(0.02));
    CHECK(e->tracks().track(0).active());
    e->stopSong();
    e->seekSong(1.0e9);
    CHECK(e->songPlace() <= 4.0 * kSongBars);
    e->seekSong(-3.0);
    CHECK(e->songPlace() == 0.0);
    e->seekSong(32.0);  // behind the end there is nothing to play, so it starts at the beginning
    e->playSong(true);
    render(*e, 2048);
    CHECK(e->songPlace() < 1.0);

    CHECK(barBefore(6.0) == 4.0);
    CHECK(barBefore(4.0) == 0.0);
    CHECK(barBefore(0.0) == 0.0);
    CHECK(barAfter(4.0) == 8.0);
    CHECK(barAfter(5.5) == 8.0);
}

TEST_CASE("playing one sequencer plays no other, and the top Play plays them all") {
    auto e = makeEngine();
    e->clock().setPlaying(false);
    e->clock().setBpm(240.f);
    e->tracks().setTrackCount(3);
    for (int t = 0; t < 3; ++t) {
        Sequencer& seq = e->tracks().track(t).seq();
        seq.setParam(Sequencer::POn, 1.f);
        for (int k = 0; k < 16; ++k) seq.setStep(k, {true, static_cast<uint8_t>(60 + t), 100, 1.f});
    }
    e->tracks().track(2).looper().setNotes({{0, 8 * kLoopTicks, 50, 100}});
    e->tracks().track(2).looper().setParam(Looper::POn, 1.f);
    render(*e, 256);
    const auto playing = [&] {
        render(*e, 4800);
        return std::array<bool, 3>{e->tracks().track(0).holding(), e->tracks().track(1).holding(), e->tracks().track(2).holding()};
    };
    using Who = std::array<bool, 3>;
    CHECK(playing() == Who{false, false, false});
    e->playSequencer(1, true);
    CHECK(playing() == Who{false, true, false});
    CHECK(e->playingSequencer(1));
    CHECK_FALSE(e->playingSequencer(0));
    e->playSequencer(0, true);  // joins in
    CHECK(playing() == Who{true, true, false});
    e->playSequencer(1, false);
    CHECK(playing() == Who{true, false, false});
    CHECK(e->clock().playing());
    e->playSequencer(0, false);  // the last one takes the transport along
    CHECK(playing() == Who{false, false, false});
    CHECK_FALSE(e->clock().playing());
    for (int t = 0; t < 3; ++t) CHECK(e->tracks().track(t).seq().on());  // what is switched on stays so
    e->clock().setPlaying(true);
    CHECK(playing() == Who{true, true, true});
    // Stopping one of many leaves the others alone.
    e->playSequencer(0, false);
    CHECK(playing() == Who{false, true, true});
    CHECK(e->clock().playing());
    // A switch that is turned off and on plays at once, also on a track that waits.
    e->tracks().track(0).seq().setParam(Sequencer::POn, 0.f);
    render(*e, 256);
    e->tracks().track(0).seq().setParam(Sequencer::POn, 1.f);
    CHECK(playing() == Who{true, true, true});
    // And from the song, only the one that was asked for.
    e->clock().setPlaying(false);
    render(*e, 256);
    e->song().lane(2).set({{0, 4, 0}});
    e->playSong(true);
    CHECK(playing() == Who{false, false, true});
    e->playSequencer(0, true);
    CHECK_FALSE(e->song().on());
    CHECK(playing() == Who{true, false, false});
}

TEST_CASE("sixteen tracks play, and each has a lane, a channel and a color of its own") {
    auto e = drone(kMaxTracks);
    CHECK(kMaxTracks == 16);
    for (int t = 0; t < kMaxTracks; ++t) {
        for (int u = 0; u < t; ++u) CHECK(e->tracks().track(t).label().color != e->tracks().track(u).label().color);
        e->song().lane(t).set({{t, 1, 0}});
    }
    e->playSong(true);
    for (int bar = 0; bar < kMaxTracks; ++bar) {
        render(*e, kBar / 2);
        for (int t = 0; t < kMaxTracks; ++t) CHECK(e->tracks().track(t).holding() == (t == bar));
        render(*e, kBar / 2);
    }
    render(*e, kBar);
    e->tracks().setRouting(Routing::ByChannel);
    render(*e, 256, {noteOnEvent(15, 64, 100)});
    CHECK(e->tracks().track(15).holding());
    CHECK_FALSE(e->tracks().track(7).holding());
}

TEST_CASE("setups and tracks keep fades and keyframes, and older ones have none") {
    TempDir dir("shapes");
    PresetStore store(SYNTH_PRESET_DIR, dir.path());
    auto e = drone(12);
    const ClipShape shape{4, 8, -3.f, -0.5f, 0.f, 0.f, 0.5f};
    e->song().lane(11).set({{0, 4, 0, shape}, {5, 1, 0}});
    e->song().fader(11).set({{0, -6.f}, {64, 0.f}});
    e->song().fader(kMasterFader).set({{16, 0.f}, {32, kSilentDb}});
    const std::string saved = dumpSetup(*e), track = dumpWholeTrack(*e, 11, "Init");
    auto f = makeEngine();
    REQUIRE(applySetup(*f, saved));
    CHECK(f->tracks().trackCount() == 12);
    CHECK(f->song().lane(11).blocks() == e->song().lane(11).blocks());
    for (int i = 0; i <= kMasterFader; ++i) CHECK(f->song().fader(i).keys() == e->song().fader(i).keys());
    CHECK(dumpSetup(*f) == saved);
    // Where the song was stopped doesn't count as a change.
    e->seekSong(8.0);
    render(*e, 256);
    CHECK(e->tracks().mixer().masterDb() == kSilentDb);
    CHECK(dumpSetup(*e) == saved);

    REQUIRE(applyWholeTrack(*f, 3, track));
    CHECK(f->song().lane(3).blocks() == e->song().lane(11).blocks());
    CHECK(f->song().fader(3).keys() == e->song().fader(11).keys());
    // A track that goes takes its keyframes along, and the next one moves up with its own.
    store.removeTrack(*f, 3);
    CHECK(f->song().fader(3).empty());
    CHECK(f->song().fader(10).keys() == e->song().fader(11).keys());

    REQUIRE(applySetup(*f, R"({"voices":2,"voice":[{},{}],"song":{"on":true,"tracks":[[[0,4,0]],[[1,1,8,{"fade_in":"x","level":-900,"filter":[1]}],[3,1]]]}})"));
    CHECK(f->song().lane(0).blocks() == SongBlocks{{0, 4, 0}});
    CHECK(f->song().lane(1).blocks() == SongBlocks{{1, 1, 8, {0, 0, kClipLeastDb, 0.f, 0.f, 0.f, 0.f}}});
    for (int i = 0; i <= kMasterFader; ++i) CHECK(f->song().fader(i).empty());
}

TEST_CASE("shapes and keyframes may change at any moment, and need no memory while they play") {
    auto e = drone(4);
    e->song().setRepeats(true);
    e->song().setRecordsFaders(true);
    for (int i = 0; i <= kMasterFader; ++i) e->song().fader(i).set({{0, 0.f}, {20, -20.f}, {40, 0.f}});
    e->playSong(true);
    render(*e, 4800);
    std::vector<float> out(512);
    trappedAllocations = 0;
    allocationTrap = true;
    for (int i = 0; i < 400; ++i) e->process(out.data(), 256, nullptr, 0);
    allocationTrap = false;
    CHECK(trappedAllocations == 0);

    std::atomic<bool> done{false};
    std::thread panel([&] {
        for (int i = 0; !done; ++i) {
            const float x = static_cast<float>(i % 50) / 25.f - 1.f;
            e->song().lane(i % 4).set({{0, 4, 0, {i % 64, i % 30, -static_cast<float>(i % 20), x, -x, x, -x}}});
            e->song().fader(i % 17).set(i % 5 ? FaderKeys{{i % 40, x}, {50, -10.f}} : FaderKeys{});
            e->tracks().mixer().setTrackLevelDb(i % 4, x);
            if (i % 9 == 0) e->seekSong(static_cast<double>(i % 16));
        }
    });
    for (int i = 0; i < (kSlowBuild ? 60 : 600); ++i) {
        e->process(out.data(), 256, nullptr, 0);
        CHECK(peak(out) <= 1.f);
    }
    done = true;
    panel.join();
}

TEST_CASE("controllers with eight faders reach tracks 9 to 16") {
    constexpr const char* kPort = "APC mini mk2 Contr";
    const std::filesystem::path maps = std::filesystem::path(SYNTH_PRESET_DIR).parent_path() / "maps";
    const TempDir user("banks");
    auto e = makeEngine();
    Controllers c(*e, maps, user.path());
    c.use({kPort}, {});
    FinalMixer& mix = e->tracks().mixer();
    const auto fader = [&](int number, int value) { c.mapper().handle({0xB0, static_cast<uint8_t>(47 + number), static_cast<uint8_t>(value)}, kPort); };
    const auto press = [&](int note) { c.mapper().handle(noteOnEvent(0, note, 127), kPort); };
    constexpr int kShift = 122;
    const auto sweep = [&](int number) {
        for (const int v : {0, 127, 0}) fader(number, v);  // across the value on the screen, so it takes over
    };
    e->tracks().setTrackCount(8);
    press(kShift);  // with eight tracks there is nothing to switch to
    sweep(3);
    CHECK(mix.trackLevelDb(2) == kSilentDb);
    e->tracks().setTrackCount(12);
    press(kShift);
    CHECK(c.targets().bank() == 1);
    sweep(4);
    CHECK(mix.trackLevelDb(3) == 0.f);
    CHECK(mix.trackLevelDb(11) == kSilentDb);
    sweep(5);  // there is no track 13
    CHECK(mix.trackLevelDb(12) == 0.f);
    CHECK(mix.trackLevelDb(4) == 0.f);
    press(56 + 1);
    CHECK(e->tracks().selectedIndex() == 9);
    // The track buttons have another color there.
    std::map<int, int> colors;
    for (const DeviceMessage& m : c.mapper().lightChanges(1000)) colors[m.message.data1] = m.message.data2;
    const ControlMap& map = *c.mapOf(kPort);
    CHECK(colors[56] == map.colors.at("sky"));
    CHECK(colors[56 + 4] == 0);
    press(kShift);
    CHECK(c.targets().bank() == 0);
    // Selecting a track on the screen shows its eight.
    c.followSelection(9);
    c.followSelection(10);
    CHECK(c.targets().bank() == 1);
    press(kShift);
    c.followSelection(10);
    CHECK(c.targets().bank() == 0);  // the button wins until another track is selected
    // What the map says about a track is found from either one.
    CHECK(c.controlsFor("voice3.mixer.level") == "Fader 3");
    CHECK(c.controlsFor("voice11.mixer.level") == "Fader 3");
}

TEST_CASE("a changed map from before there were 16 tracks gets the switch, and keeps its changes") {
    const std::filesystem::path maps = std::filesystem::path(SYNTH_PRESET_DIR).parent_path() / "maps";
    const TempDir user("oldmap");
    MapStore store(maps, user.path());
    const ControlMap factory = store.find("Akai APC mini mk2")->map;
    REQUIRE(factory.banks);
    // As it was then, with two changes by the user.
    ControlMap old = factory;
    old.banks = false;
    old.assignments.erase("Shift");
    std::erase_if(old.controls, [](const DeviceControl& c) { return c.name == "Shift"; });
    for (auto& [control, a] : old.assignments)
        if (const auto slot = trackIn(a.target, "slot")) a.target = trackId(slot->track, slot->rest);
    old.assignments["Fader 2"] = {"selected.filters.lp.cutoff", {}};
    old.assignments["Fader 5"] = {"voice1.filters.lp.cutoff", {}};
    REQUIRE(store.save(old));
    const ControlMap now = store.find("Akai APC mini mk2")->map;
    CHECK(store.find("Akai APC mini mk2")->own);
    CHECK(now.assignments.at("Fader 1").target == "slot1.mixer.level");
    CHECK(now.assignments.at("Fader 2").target == "selected.filters.lp.cutoff");
    CHECK(now.assignments.at("Fader 5").target == "voice1.filters.lp.cutoff");
    CHECK(now.assignments.at("Shift").target == "bank.switch");
    // Once that is done, the user may still choose "Track 1 only".
    ControlMap later = now;
    later.assignments["Fader 1"] = {"voice1.mixer.level", {}};
    later.assignments.erase("Shift");
    REQUIRE(store.save(later));
    CHECK(store.find("Akai APC mini mk2")->map == later);
}

TEST_CASE("ids of tracks with one and two digits are read and written") {
    CHECK(trackIn("voice1.mixer.level")->track == 0);
    CHECK(trackIn("voice16.mixer.level")->track == 15);
    CHECK(trackIn("voice16.mixer.level")->rest == "mixer.level");
    for (const char* bad : {"voice0.x", "voice17.x", "voice01.x", "voice.x", "voices.add", "voice3", "voice123.x", "selected.x", ""}) CHECK_FALSE(trackIn(bad));
    CHECK(trackId(11, "loop.on") == "voice12.loop.on");
    CHECK(ControlTargets::followingSelection("voice12.loop.on") == "selected.loop.on");
    CHECK(ControlTargets::forTrack("selected.loop.on", 11) == "voice12.loop.on");
    CHECK(ControlTargets::forSlot("voice12.loop.on") == "slot4.loop.on");
}
