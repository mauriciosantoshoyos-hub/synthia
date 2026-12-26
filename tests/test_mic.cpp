// SPDX-License-Identifier: GPL-3.0-or-later
// Mic tracks: the way of the sound from the microphone into takes, and back out of them.
#include "core/files.h"
#include "doctest.h"
#include "helpers.h"
#include "mic/take_file.h"
#include "presets/preset_store.h"
#include "project/project.h"

#include <array>
#include <deque>
#include <limits>
#include <set>
#include <thread>

using namespace synth;
using namespace test;
namespace fs = std::filesystem;

namespace {

/// Bring sound and render, block by block. `mic(n)` is what the microphone hears at sample n, counted from the start.
template <typename Fn>
std::vector<float> perform(AudioEngine& e, int frames, int64_t& clock, Fn mic) {
    std::vector<float> out(2 * static_cast<std::size_t>(frames));
    std::array<float, 256> in{};
    for (int at = 0; at < frames; at += 256) {
        const int n = std::min(256, frames - at);
        for (int i = 0; i < n; ++i) in[static_cast<std::size_t>(i)] = mic(clock + i);
        e.pushMic({in.data(), static_cast<std::size_t>(n)});
        e.process(out.data() + 2 * at, n, nullptr, 0);
        clock += n;
    }
    return out;
}

/// One mic track without filters or effects, so that what comes out is what went in.
std::unique_ptr<AudioEngine> micEngine(int bars = 0) {
    auto e = makeEngine();
    e->tracks().setTrackCount(1);
    Track& t = e->tracks().track(0);
    t.mic().setOn(true);
    t.filters().setParam(0, 0.f);
    t.looper().setParam(Looper::PBars, static_cast<float>(bars));
    e->clock().setPlaying(false);
    e->setMicDelay(0.f);
    e->clock().setBpm(240.f);  // a bar takes a second
    return e;
}
constexpr int kBar = 48000;
/// What the mixer leaves of a track in the middle, on each side.
const float kMiddle = std::sqrt(0.5f);

TakePtr makeTake(const std::string& id, int frames, float level) {
    auto t = std::make_shared<Take>(id, frames, kRate, 240.f);
    for (int i = 0; i < frames; ++i) t->put(i, level * static_cast<float>(std::sin(0.03 * i)));
    return t;
}
float silent(int64_t) { return 0.f; }
}  // namespace

TEST_CASE("the microphone's sound passes unchanged when both devices share a clock") {
    MicInput mic;
    mic.prepare(256);
    std::vector<float> in, out;
    for (int block = 0; block < 400; ++block) {
        std::vector<float> part(256);
        for (int i = 0; i < 256; ++i) part[static_cast<std::size_t>(i)] = static_cast<float>(std::sin(0.05 * (block * 256 + i)));
        in.insert(in.end(), part.begin(), part.end());
        mic.push(part);
        std::array<float, 256> got{};
        mic.pull(got.data(), 256);
        out.insert(out.end(), got.begin(), got.end());
    }
    // It arrives late by a fixed number of samples.
    int late = -1;
    for (int d = 0; d < 2000 && late < 0; ++d) {
        bool same = true;
        for (std::size_t i = 20000; same && i < 21000; ++i) same = out[i] == in[i - static_cast<std::size_t>(d)];
        if (same) late = d;
    }
    REQUIRE(late >= 0);
    bool all = true;
    for (std::size_t i = 5000; i < out.size(); ++i) all = all && out[i] == in[i - static_cast<std::size_t>(late)];
    CHECK(all);
    CHECK(static_cast<float>(late) < mic.waiting() + 10.f);
    CHECK(mic.takePeak() > 0.9f);
    CHECK(mic.takePeak() == 0.f);
}

TEST_CASE("two devices whose clocks drift apart don't lose sound for minutes") {
    for (const double drift : {1.0003, 0.9997}) {
        MicInput mic;
        mic.prepare(256);
        double owed = 0.0;
        int64_t at = 0;
        float last = 0.f, worst = 0.f;
        for (int block = 0; block < 60000; ++block) {  // more than five minutes
            owed += 256 * drift;
            while (owed >= 128.0) {
                std::array<float, 128> part{};
                for (float& x : part) x = static_cast<float>(std::sin(0.02 * static_cast<double>(at++)));
                mic.push(part);
                owed -= 128.0;
            }
            std::array<float, 256> got{};
            mic.pull(got.data(), 256);
            for (const float x : got) {
                if (block > 20) worst = std::max(worst, std::fabs(x - last));
                last = x;
            }
        }
        CAPTURE(drift);
        CHECK(worst < 0.021f);  // the wave itself moves by 0.02
    }
}

TEST_CASE("a mic that stops and comes back starts afresh, without noise") {
    MicInput mic;
    mic.prepare(256);
    std::array<float, 256> part{}, got{};
    part.fill(0.5f);
    for (int i = 0; i < 50; ++i) {
        mic.push(part);
        mic.pull(got.data(), 256);
    }
    for (int i = 0; i < 20; ++i) mic.pull(got.data(), 256);
    CHECK(peak({got.begin(), got.end()}) == 0.f);
    for (int i = 0; i < 300; ++i) mic.push(part);  // the program was held up
    mic.pull(got.data(), 256);
    mic.push(part);
    mic.pull(got.data(), 256);
    CHECK(got[255] == doctest::Approx(0.5f));
    part.fill(std::numeric_limits<float>::quiet_NaN());
    for (int i = 0; i < 10; ++i) {
        mic.push(part);
        mic.pull(got.data(), 256);
        for (const float x : got) CHECK(std::isfinite(x));
    }
}

TEST_CASE("Rec counts in a bar, records one round, stops by itself and plays it back in time") {
    auto e = micEngine();
    int64_t clock = 0;
    perform(*e, 4800, clock, silent);
    e->record(0, true);
    CHECK_FALSE(e->clock().playing());
    const auto counted = perform(*e, kBar / 2, clock, silent);
    CHECK(e->countIn() == 3);
    perform(*e, 1024, clock, silent);
    CHECK(e->countIn() == 2);
    CHECK(peak(counted) > 0.1f);  // the clicks
    CHECK_FALSE(e->clock().playing());
    CHECK(e->tracks().track(0).looper().recording());
    perform(*e, kBar / 2 - 1024 + 256, clock, silent);
    CHECK(e->clock().playing());
    CHECK(e->tracks().track(0).mic().writing());

    // A tone from a quarter to a half of the bar, as a singer would hear it.
    const int64_t begin = clock - 256 + (4800 + kBar) % 256;
    const auto sung = [&](int64_t n) {
        const int64_t at = (n - begin) % kBar;
        return at >= kBar / 4 && at < kBar / 2 ? 0.5f * static_cast<float>(std::sin(0.1 * static_cast<double>(at))) : 0.f;
    };
    const auto during = perform(*e, kBar - 512, clock, sung);
    CHECK(peak(during) < 1.0e-4f);  // nobody hears it before it is asked for
    CHECK(e->tracks().track(0).looper().recording());
    perform(*e, 2048, clock, silent);
    CHECK_FALSE(e->tracks().track(0).looper().recording());
    CHECK_FALSE(e->tracks().track(0).mic().writing());
    const TakePtr take = e->tracks().track(0).mic().takes().get(0);
    REQUIRE(take);
    CHECK(take->frames() == kBar);
    CHECK_FALSE(take->open());
    CHECK(e->tracks().track(0).looper().on());

    e->clock().setPlaying(false);
    render(*e, 24000);
    e->clock().playFrom(0.0);
    const auto played = render(*e, 2 * kBar);
    float most = 0.f;
    for (int i = 200; i < kBar - 200; ++i)
        for (const int round : {0, kBar}) most = std::max(most, std::fabs(played[2 * static_cast<std::size_t>(i + round)] - kMiddle * take->at(i)));
    CHECK(most < 1.0e-4f);
    // The tone starts where it was sung. Only the wait inside the program is left when no delay is set.
    int first = 0;
    while (first < kBar && std::fabs(take->at(first)) < 0.01f) ++first;
    CHECK(first > kBar / 4 - 300);
    CHECK(first < kBar / 4 + 1100);
}

TEST_CASE("the delay moves what was sung to where it was meant") {
    // The microphone hears the engine's own click, `air` samples after it was rendered: a loopback.
    auto e = micEngine();
    constexpr int air = 1500;
    std::deque<float> way(air, 0.f);
    std::vector<float> out(512);
    std::array<float, 256> in{};
    const auto run = [&](int blocks) {
        for (int b = 0; b < blocks; ++b) {
            for (float& x : in) {
                x = way.front();
                way.pop_front();
            }
            e->pushMic(in);
            e->process(out.data(), 256, nullptr, 0);
            for (int i = 0; i < 256; ++i) way.push_back(out[2 * static_cast<std::size_t>(i)]);
        }
    };
    run(20);
    e->latencyMeter().start();
    run(900);
    CHECK_FALSE(e->latencyMeter().running());
    const auto late = e->latencyMeter().takeResult();
    REQUIRE(late);
    CHECK(*late > air);
    CHECK(*late < air + 1200);
    CHECK_FALSE(e->latencyMeter().takeResult());

    e->setMicDelay(1000.f * static_cast<float>(*late) / kRate);
    e->metronome().setOn(true);
    e->record(0, true);
    run(2 * kBar / 256 + 40);
    const TakePtr take = e->tracks().track(0).mic().takes().get(0);
    REQUIRE(take);
    CHECK_FALSE(take->open());
    // The clicks were rendered on the beats, so they have to be on the beats of the take.
    for (const int beat : {1, 2, 3}) {
        int at = beat * kBar / 4 - 2000;
        while (at < kBar && std::fabs(take->at(at)) < 0.05f) ++at;
        CHECK(std::abs(at - beat * kBar / 4) < 60);
    }
}

TEST_CASE("a delay that can't be measured is reported") {
    auto e = micEngine();
    int64_t clock = 0;
    uint32_t dice = 1;
    e->latencyMeter().start();
    perform(*e, 5 * kBar, clock, [&](int64_t) {
        dice = dice * 1664525u + 1013904223u;
        return 0.02f * static_cast<float>(static_cast<int32_t>(dice)) / 2147483648.f;
    });
    CHECK_FALSE(e->latencyMeter().running());
    CHECK_FALSE(e->latencyMeter().takeResult());
    CHECK(e->latencyMeter().takeFailure());
    CHECK_FALSE(e->latencyMeter().takeFailure());
}

TEST_CASE("a short recording replaces only what was sung over, and the old take can come back") {
    auto e = micEngine();
    Track& t = e->tracks().track(0);
    const TakePtr old = makeTake("old", kBar, 0.3f);
    t.mic().takes().set(0, old);
    t.looper().setParam(Looper::POn, 1.f);
    int64_t clock = 0;
    const auto loud = [](int64_t) { return 0.8f; };
    perform(*e, 4096, clock, loud);
    e->clock().playFrom(0.0);
    perform(*e, 12288, clock, loud);
    e->record(0, true);
    CHECK(e->countIn() == 0);
    perform(*e, 9600, clock, loud);
    e->record(0, false);
    perform(*e, 4096, clock, loud);
    const TakePtr now = t.mic().takes().get(0);
    REQUIRE(now != old);
    CHECK_FALSE(now->open());
    CHECK(now->at(6000) == old->at(6000));
    CHECK(now->at(15000) == doctest::Approx(0.8f));
    CHECK(now->at(30000) == old->at(30000));
    float step = 0.f;
    for (int i = 1; i < kBar; ++i) step = std::max(step, std::fabs(now->at(i) - now->at(i - 1)));
    CHECK(step < 0.02f);  // no click where they meet
    CHECK(t.mic().takes().hasBefore(0));
    t.mic().takes().bringBack(0);
    CHECK(t.mic().takes().get(0) == old);
    t.clearLoop(0);
    CHECK_FALSE(t.loopFilled(0));
    t.mic().takes().bringBack(0);
    CHECK(t.loopFilled(0));
}

TEST_CASE("a take that was replaced is freed, but not while it may still be playing") {
    auto e = micEngine();
    Track& t = e->tracks().track(0);
    TakePtr take = makeTake("a", kBar, 0.3f);
    const std::weak_ptr<Take> watched = take;
    t.mic().takes().set(0, std::move(take));
    t.mic().takes().setAll({});
    t.mic().setOn(false);  // even when the track is of another kind by now
    t.mic().takes().tidy();
    CHECK_FALSE(watched.expired());
    render(*e, 2 * kBar);
    t.mic().takes().tidy();
    CHECK(watched.expired());
}

TEST_CASE("takes start, stop, loop and change places without a click") {
    auto e = micEngine();
    Track& t = e->tracks().track(0);
    t.mic().takes().set(0, makeTake("a", kBar, 0.4f));
    t.mic().takes().set(1, makeTake("b", kBar, 0.4f));
    t.looper().setLength(1, 0, 0);
    t.looper().setParam(Looper::POn, 1.f);
    std::vector<float> all;
    const auto go = [&](int frames) {
        const auto part = leftOf(render(*e, frames));
        all.insert(all.end(), part.begin(), part.end());
    };
    e->clock().playFrom(0.0);
    go(30000);
    t.looper().select(1);
    go(7000);
    e->clock().playFrom(0.5);
    go(5000);
    t.looper().setParam(Looper::POn, 0.f);
    go(3000);
    t.looper().setParam(Looper::POn, 1.f);
    go(60000);
    t.clearLoop(1);
    go(3000);
    CHECK(biggestStep(all) < 0.02f);
    CHECK(rms(all) > 0.1f);
}

TEST_CASE("in the song, a take plays where its block is, and starts at the block's beginning") {
    auto e = micEngine();
    Track& t = e->tracks().track(0);
    const TakePtr take = makeTake("a", kBar, 0.4f);
    t.mic().takes().set(2, take);
    t.looper().setLength(2, 0, 0);
    e->song().lane(0).set({{1, 2, 2}});
    e->song().setOn(true);
    e->clock().playFrom(0.0);
    const auto out = leftOf(render(*e, 4 * kBar));
    CHECK(peak({out.begin(), out.begin() + kBar - 1}) < 1.0e-5f);
    float most = 0.f;
    for (int i = 200; i < kBar - 200; ++i)
        for (const int bar : {1, 2}) most = std::max(most, std::fabs(out[static_cast<std::size_t>(bar * kBar + i)] - kMiddle * take->at(i)));
    CHECK(most < 1.0e-4f);
    CHECK(peak({out.begin() + 3 * kBar + 200, out.end()}) < 1.0e-4f);
}

TEST_CASE("a take at another tempo or rate keeps its pitch, and is cut or followed by silence") {
    auto e = micEngine();
    Track& t = e->tracks().track(0);
    auto slow = std::make_shared<Take>("slow", 24000, 24000.f, 240.f);
    for (int i = 0; i < 24000; ++i) slow->put(i, 0.5f * static_cast<float>(std::sin(6.283185307 * 440.0 * i / 24000.0)));
    t.mic().takes().set(0, slow);
    t.looper().setParam(Looper::POn, 1.f);
    e->clock().setBpm(120.f);  // now a bar takes two seconds
    e->clock().playFrom(0.0);
    const auto out = leftOf(render(*e, 2 * kBar));
    CHECK(std::abs(risingCrossings({out.begin(), out.begin() + kBar}) - 440) <= 1);
    CHECK(peak({out.begin() + kBar + 200, out.end()}) < 1.0e-4f);
}

TEST_CASE("the singer is heard only when asked, and Panic ends it") {
    auto e = micEngine();
    Track& t = e->tracks().track(0);
    int64_t clock = 0;
    const auto tone = [](int64_t n) { return 0.5f * static_cast<float>(std::sin(0.05 * static_cast<double>(n))); };
    CHECK(peak(perform(*e, 9600, clock, tone)) == 0.f);
    t.mic().setHears(true);
    const auto heard = perform(*e, 9600, clock, tone);
    CHECK(peak(heard) == doctest::Approx(0.5f * kMiddle).epsilon(0.02));
    CHECK(biggestStep(leftOf(heard)) < 0.03f);
    e->panic();
    perform(*e, 4800, clock, tone);
    CHECK_FALSE(t.mic().hears());
    CHECK(peak(perform(*e, 4800, clock, tone)) < 1.0e-4f);
    // Another track takes no sound from it, and doesn't even make the engine listen.
    t.mic().setOn(false);
    CHECK_FALSE(e->tracks().wantsMic());
}

TEST_CASE("stopping during the count-in records nothing, and Play cuts it short") {
    auto e = micEngine();
    int64_t clock = 0;
    e->record(0, true);
    perform(*e, 9600, clock, silent);
    CHECK(e->countIn() > 0);
    e->record(0, false);
    perform(*e, 2 * kBar, clock, silent);
    CHECK(e->countIn() == 0);
    CHECK_FALSE(e->clock().playing());
    e->record(0, true);
    perform(*e, 9600, clock, silent);
    e->clock().setPlaying(true);
    perform(*e, 512, clock, silent);
    CHECK(e->countIn() == 0);
    CHECK(e->tracks().track(0).mic().writing());
    // The transport stops: so does the recording, and the light on Rec goes out.
    e->clock().setPlaying(false);
    perform(*e, 4800, clock, silent);
    CHECK_FALSE(e->tracks().track(0).mic().writing());
    CHECK_FALSE(e->tracks().track(0).looper().recording());
}

TEST_CASE("a mic track plays no notes and takes none away from the others") {
    auto e = makeEngine();
    e->tracks().setTrackCount(2);
    e->tracks().track(0).mic().setOn(true);
    e->tracks().setRouting(Routing::RoundRobin);
    for (const int key : {60, 64, 67}) {
        CHECK(rms(render(*e, 4800, {noteOnEvent(0, key, 100)})) > 0.001f);
        render(*e, 256, {noteOffEvent(0, key)});
        CHECK(e->tracks().track(0).activeNotes() == 0);
    }
}

TEST_CASE("the audio thread neither allocates nor waits while it records and plays takes") {
    auto e = micEngine();
    int64_t clock = 0;
    e->tracks().track(0).mic().setHears(true);
    e->record(0, true);
    std::vector<float> out(512);
    std::array<float, 256> in{};
    trappedAllocations = 0;
    const auto trap = [](bool on) { allocationTrap = on; };
    trap(true);
    for (int i = 0; i < 4 * kBar / 256; ++i) {
        e->pushMic(in);
        e->process(out.data(), 256, nullptr, 0);
    }
    trap(false);
    CHECK(trappedAllocations == 0);
    CHECK_FALSE(e->tracks().track(0).looper().recording());
    (void)clock;
}

TEST_CASE("takes can be recorded, replaced and looked at while everything plays") {
    auto e = micEngine();
    std::atomic<bool> stop{false};
    std::thread audio([&] {
        std::vector<float> out(512);
        std::array<float, 256> in{};
        in.fill(0.1f);
        while (!stop) {
            e->pushMic(in);
            e->process(out.data(), 256, nullptr, 0);
        }
    });
    Track& t = e->tracks().track(0);
    for (int i = 0; i < (kSlowBuild ? 40 : 300); ++i) {
        e->record(0, i % 3 != 2);
        if (const TakePtr take = t.mic().takes().get(0)) CHECK(take->peak(0.0, 1.0) >= 0.f);
        if (i % 5 == 0) t.clearLoop(0);
        if (i % 7 == 0) t.mic().takes().bringBack(0);
        if (i % 11 == 0) applySetup(*e, dumpSetup(*e), collectTakes(*e));
        e->clock().setPlaying(i % 4 != 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    stop = true;
    audio.join();
}

TEST_CASE("setups and projects keep the takes, and files of other people can't leave the folder") {
    const TempDir dir("mic-setup");
    PresetStore presets(SYNTH_PRESET_DIR, dir.path() / "own");
    auto e = makeEngine();
    presets.clear(*e);
    presets.addTrack(*e, true);
    REQUIRE(e->tracks().trackCount() == 2);
    Track& t = e->tracks().track(1);
    CHECK(t.mic().on());
    CHECK(presets.current(1) == "Clean Voice");
    CHECK_FALSE(presets.edited(*e, 1));
    t.mic().takes().set(0, makeTake("2026-01-01T000000-take-2A1", 40000, 0.5f));
    t.mic().takes().set(3, makeTake("2026-01-01T000000-take-2D2", 20000, 0.25f));
    t.mic().setHears(true);
    const std::string text = dumpSetup(*e);
    REQUIRE(presets.saveSetup(*e, "Song v1.2", false) == PresetResult::Ok);
    CHECK(fs::exists(dir.path() / "own" / "setups" / "Song v1.2.takes" / "2026-01-01T000000-take-2A1.wav"));

    const auto same = [&](AudioEngine& other, int track) {
        const TakePtr a = other.tracks().track(track).mic().takes().get(0), d = other.tracks().track(track).mic().takes().get(3);
        REQUIRE(a);
        REQUIRE(d);
        CHECK(a->frames() == 40000);
        CHECK(d->frames() == 20000);
        CHECK(a->bpm() == 240.f);
        bool equal = true;
        for (int i = 0; i < 40000; ++i) equal = equal && a->at(i) == t.mic().takes().get(0)->at(i);
        CHECK(equal);
        CHECK_FALSE(other.tracks().track(track).mic().hears());
    };
    auto f = makeEngine();
    PresetStore again(SYNTH_PRESET_DIR, dir.path() / "own");
    REQUIRE(again.loadSetup(*f, "Song v1.2") == PresetResult::Ok);
    same(*f, 1);
    CHECK(dumpSetup(*f) == text);
    again.clear(*f);
    CHECK_FALSE(f->tracks().track(1).mic().on());
    // An unchanged setup isn't kept, so change it first.
    REQUIRE(again.loadSetup(*f, "Song v1.2") == PresetResult::Ok);
    f->clock().setBpm(77.f);
    again.clear(*f);
    again.restoreTracks(*f);
    same(*f, 1);

    // Tracks that move up take their takes along, and a removed one comes back with them.
    again.addTrack(*f, false);
    again.removeTrack(*f, 0);
    same(*f, 0);
    again.removeTrack(*f, 0);
    CHECK_FALSE(f->tracks().track(0).mic().on());
    again.addTrack(*f, true);
    same(*f, 1);

    // As a project, and as a single track.
    const ExportPlan plan = planProject(*e, presets, dir.path() / "project", true, 32);
    REQUIRE(writeProject(*e, presets, "p", plan, "{}", {}));
    auto g = makeEngine();
    PresetStore third(SYNTH_PRESET_DIR, dir.path() / "third");
    const auto project = readProject(dir.path() / "project");
    REQUIRE(project);
    REQUIRE(openProject(*g, third, *project, readTakes(dir.path() / "project", project->setup)));
    same(*g, 1);
    const fs::path one = dir.path() / "project" / "tracks" / "2-Clean-Voice.json";
    const auto track = parseTrackFile(readTextFile(one).value_or(""));
    REQUIRE(track);
    REQUIRE(openTrack(*g, third, *track, readTakes(one, track->track)));
    same(*g, 2);
    const ExportPlan alone = planTrack(*e, presets, 1, dir.path() / "alone", true, 32);
    REQUIRE(writeTrack(*e, presets, 1, alone));
    CHECK(fs::exists(dir.path() / "alone" / "takes" / "2026-01-01T000000-take-2D2.wav"));
    CHECK(readTakes(*trackFile(dir.path() / "alone"), track->track).size() == 2);

    // The sound files have the take, and there is no MIDI file.
    std::atomic<float> progress{0.f};
    const std::atomic<bool> cancel{false};
    REQUIRE(bounce(alone.setup, alone.takes, alone.sampleRate, alone.passes, alone.files, progress, cancel).result == BounceResult::Ok);
    CHECK(fs::exists(dir.path() / "alone" / "alone.wav"));
    CHECK_FALSE(fs::exists(dir.path() / "alone" / "alone.mid"));

    // Deleting and renaming.
    REQUIRE(again.rename(PresetKind::Setup, "Song v1.2", "Other") == PresetResult::Ok);
    CHECK(fs::exists(dir.path() / "own" / "setups" / "Other.takes"));
    REQUIRE(again.remove(PresetKind::Setup, "Other") == PresetResult::Ok);
    CHECK_FALSE(fs::exists(dir.path() / "own" / "setups" / "Other.takes"));

    for (const char* bad : {"", "../x", "a/b", "a.b", "a b"}) CHECK_FALSE(validTakeId(bad));
    CHECK(loadTakes(dir.path(), {{"../project/mix", 120.f}, {"missing", 120.f}}).empty());
    CHECK_FALSE(saveTakes(dir.path(), {{"../bad", makeTake("../bad", 10, 1.f)}}));
}

TEST_CASE("every preset for the microphone lets a voice through, at about the same level") {
    PresetStore presets(SYNTH_PRESET_DIR, "/nonexistent");
    int found = 0;
    for (const PresetEntry& p : presets.sounds()) {
        if (p.category != kMicCategory) continue;
        ++found;
        CAPTURE(p.name);
        auto e = makeEngine();
        presets.clear(*e);
        Track& t = e->tracks().track(0);
        t.mic().setOn(true);
        CHECK(PresetStore::suits(p, t));
        REQUIRE(presets.load(*e, 0, p.name) == PresetResult::Ok);
        t.mic().setHears(true);
        int64_t clock = 0;
        // Many harmonics, as in a voice, at a usual level.
        const auto x = perform(*e, 2 * kBar, clock, [](int64_t n) {
            float v = 0.f;
            for (int h = 1; h < 14; ++h) v += static_cast<float>(std::sin(0.0216 * h * static_cast<double>(n))) / static_cast<float>(h);
            return 0.12f * v;
        });
        CHECK(peak(x) < 1.f);
        CHECK(rms(x, x.size() / 2) > 0.04f);
        CHECK(rms(x, x.size() / 2) < 0.5f);
    }
    CHECK(found == 12);
    // The arrows on a mic track stay among those for the microphone, and those of the other tracks never get there.
    auto e = makeEngine();
    presets.clear(*e);
    presets.addTrack(*e, true);
    std::set<std::string> seen;
    for (int i = 0; i < 13; ++i) {
        CHECK(presets.step(*e, 1, 1) == PresetResult::Ok);
        seen.insert(presets.current(1));
    }
    CHECK(seen.size() == 13);  // with Init
    for (int i = 0; i < 175; ++i) {
        presets.step(*e, 0, -1);
        CHECK(presets.sounds()[static_cast<std::size_t>(presets.index(0))].category != kMicCategory);
    }
}
