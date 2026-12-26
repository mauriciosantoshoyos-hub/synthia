// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "engine/track_pool.h"
#include "engine/wav_writer.h"
#include "helpers.h"

#include <atomic>
#include <chrono>
#include <thread>

using namespace synth;
using namespace test;

namespace {
void everythingOn(AudioEngine& e) {
    e.tracks().setTrackCount(8);
    for (int i = 0; i < 8; ++i) {
        Track& v = e.tracks().track(i);
        for (Effect* fx : v.effects()) fx->setOn(true);
        for (int on : {FilterBank::PLpOn, FilterBank::PHpOn, FilterBank::PBpOn}) v.filters().setParam(on, 1.f);
        v.lfo1().setParam(Lfo::POn, 1.f);
        v.lfo2().setParam(Lfo::POn, 1.f);
        v.arp().setParam(Arpeggiator::POn, 1.f);
        v.seq().setParam(Sequencer::POn, 1.f);
        for (int s = 0; s < 32; ++s) v.seq().setStep(s, {true, static_cast<uint8_t>(40 + s), 110, 0.7f});
    }
}
std::vector<MidiEvent> eightNotes(int velocity = 100) {
    std::vector<MidiEvent> evs;
    for (int i = 0; i < 8; ++i) evs.push_back(noteOnEvent(i, 48 + i, velocity));
    return evs;
}
}  // namespace

TEST_CASE("rendering never allocates") {
    auto e = makeEngine();
    everythingOn(*e);
    std::vector<float> out(2048 * 2);
    const auto evs = eightNotes();
    for (int i = 0; i < 200; ++i) {
        allocationTrap = true;
        e->process(out.data(), i % 3 ? 256 : 2048, evs.data(), i % 50 ? 0 : 8);
        allocationTrap = false;
        if (i == 120) e->panic();
    }
    CHECK(trappedAllocations == 0);
}

TEST_CASE("eight channels make eight tracks, and other channels are ignored") {
    auto e = makeEngine();
    e->tracks().setTrackCount(8);
    CHECK(peak(render(*e, 256, eightNotes())) > 0.01f);
    for (int i = 0; i < 8; ++i) CHECK(e->tracks().track(i).active());
    auto two = makeEngine();
    CHECK(peak(render(*two, 2560, {noteOnEvent(5, 60, 100)})) == 0.f);
}

TEST_CASE("notes start on the exact sample") {
    auto e = makeEngine();
    MidiEvent late = noteOnEvent(0, 69, 100);
    late.sampleOffset = 100;
    const auto x = leftOf(render(*e, 256, {late}));
    CHECK(peak({x.begin(), x.begin() + 100}) == 0.f);
    CHECK(peak({x.begin() + 100, x.end()}) > 0.f);

    // A live event half way through the previous block lands half way through this one.
    auto live = makeEngine();
    MidiEvent ev = noteOnEvent(0, 69, 100);
    ev.time = 10.0 - 128.0 / 48000.0;
    live->pushDeviceMidi(ev);
    std::vector<float> out(512);
    live->process(out.data(), 256, nullptr, 0, 10.0);
    CHECK(peak({out.begin(), out.begin() + 250}) == 0.f);
    CHECK(peak({out.begin() + 260, out.end()}) > 0.f);
}

TEST_CASE("round robin spreads a chord and steals the oldest note") {
    auto e = makeEngine();
    e->tracks().setTrackCount(3);
    e->tracks().setRouting(Routing::RoundRobin);
    render(*e, 256, {noteOnEvent(0, 60, 100), noteOnEvent(0, 64, 100), noteOnEvent(0, 67, 100)});
    const auto note = [&](int v) { return e->tracks().track(v).soundingNote(); };
    CHECK(note(0) == 60);
    CHECK(note(1) == 64);
    CHECK(note(2) == 67);
    render(*e, 256, {noteOnEvent(0, 72, 100)});
    CHECK(note(0) == 72);
    render(*e, 256, {noteOffEvent(0, 64)});
    CHECK(note(1) == -1);
    render(*e, 256, {noteOnEvent(0, 48, 100)});
    CHECK(note(1) == 48);  // the free track, not the oldest
}

TEST_CASE("the output never passes full scale, and quiet sound passes untouched") {
    auto e = makeEngine();
    everythingOn(*e);
    for (int i = 0; i < 8; ++i) {
        Track& v = e->tracks().track(i);
        v.osc().setParam(Oscillator::PWave, 1.f);
        v.amp().setParam(Amp::PGain, 12.f);
        for (int res : {FilterBank::PLpRes, FilterBank::PHpRes, FilterBank::PBpRes}) v.filters().setParam(res, 1.f);
        for (Effect* fx : v.effects())
            for (int p = 1; p < fx->paramCount(); ++p)
                if (std::string(fx->paramInfo(p).name) == "Mix") fx->setParam(p, 1.f);
        e->tracks().mixer().setTrackLevelDb(i, 6.f);
    }
    e->tracks().mixer().setMasterDb(6.f);
    const auto x = render(*e, 96000, eightNotes(127));
    CHECK(peak(x) <= 1.f);
    CHECK(peak(x) > 0.5f);
    CHECK(e->tracks().mixer().limiting());

    FinalMixer m;
    m.prepare(kRate);
    const auto in = sine(440.f, 256, 0.9f);
    const float* ch[1] = {in.data()};
    std::vector<float> out(512);
    m.mix(out.data(), ch, ch, 256, 1, 1);
    for (std::size_t i = 0; i < 256; ++i) CHECK(out[i * 2] == doctest::Approx(in[i] * 0.70711f).epsilon(0.001));
    CHECK_FALSE(m.limiting());
}

TEST_CASE("the bottom of a level slider is silence") {
    auto e = makeEngine();
    e->tracks().mixer().setMasterDb(-90.f);
    CHECK(peak(render(*e, 2560, {noteOnEvent(0, 60, 100)})) == 0.f);
}

TEST_CASE("parallel and serial rendering match sample for sample") {
    const auto run = [](bool parallel) {
        auto e = makeEngine();
        everythingOn(*e);
        e->tracks().setParallel(parallel);
        return render(*e, 48000, eightNotes());
    };
    CHECK(run(false) == run(true));
}

TEST_CASE("the worker pool runs every item exactly once") {
    TrackPool pool;
    pool.start(3);
    std::array<std::atomic<int>, 8> hits{};
    auto job = [&](int i) { ++hits[static_cast<std::size_t>(i)]; };
    for (int round = 0; round < 20000; ++round) pool.run(1 + round % 8, job);
    for (int i = 0; i < 8; ++i) CHECK(hits[static_cast<std::size_t>(i)] == 20000 / 8 * (8 - i));
}

TEST_CASE("the worker pool finishes while its threads are often interrupted") {
    // The caller must sleep, not spin, while it waits: on a busy machine it would keep the workers from finishing.
    TrackPool pool;
    pool.start(3);
    std::atomic<int> done{0};
    auto job = [&](int i) {
        if (i % 2) std::this_thread::sleep_for(std::chrono::microseconds(200));
        ++done;
    };
    for (int round = 0; round < 200; ++round) {
        pool.run(8, job);
        CHECK(done == 8 * (round + 1));
    }
}

TEST_CASE("panic silences notes, echoes and sequencers without a click") {
    auto e = makeEngine();
    everythingOn(*e);
    const auto before = render(*e, 48000, eightNotes());
    e->panic();
    auto x = render(*e, 24000);
    CHECK(biggestStep(leftOf(x)) < 1.5f * biggestStep(leftOf(before)));
    CHECK(peak(x, 1000) == 0.f);
}

TEST_CASE("changing the track count fades the extra tracks out") {
    auto e = makeEngine();
    e->tracks().setTrackCount(8);
    render(*e, 24000, eightNotes());
    e->tracks().setTrackCount(1);
    render(*e, 2560);
    e->tracks().setTrackCount(8);
    render(*e, 256);
    CHECK(e->tracks().track(0).awake());
    for (int i = 1; i < 8; ++i) CHECK_FALSE(e->tracks().track(i).awake());  // no stuck notes
}

TEST_CASE("a silent track goes to sleep, and LFO 2 leaves the volume alone while off") {
    auto e = makeEngine();
    Track& v = e->tracks().track(0);
    v.env().setParam(Envelope::PRelease, 0.02f);
    const float plain = rms(render(*e, 24000, {noteOnEvent(0, 60, 100)}), 24000);
    render(*e, 48000, {noteOffEvent(0, 60)});
    CHECK_FALSE(v.awake());
    v.lfo2().setParam(Lfo::PVolDepth, 1.f);
    CHECK(rms(render(*e, 24000, {noteOnEvent(0, 60, 100)}), 24000) == doctest::Approx(plain).epsilon(0.02));
}

TEST_CASE("blocks longer than the internal maximum are rendered whole") {
    auto e = makeEngine();
    std::vector<float> out(5000 * 2, 9.f);
    const MidiEvent on = noteOnEvent(0, 60, 100);
    e->process(out.data(), 5000, &on, 1);
    CHECK(peak(out) < 1.f);
    CHECK(rms({out.end() - 1000, out.end()}) > 0.01f);
}

TEST_CASE("damaged MIDI is ignored") {
    auto e = makeEngine();
    CHECK(peak(render(*e, 2560, {MidiEvent{0x90, 200, 100}, MidiEvent{0x90, 60, 255}, MidiEvent{0x40, 60, 100}})) == 0.f);
}

TEST_CASE("the panel may change anything while audio runs") {
    auto e = makeEngine();
    everythingOn(*e);
    std::atomic<bool> stop{false};
    std::thread audio([&] {
        std::vector<float> out(512);
        while (!stop) e->process(out.data(), 256, nullptr, 0);
    });
    for (int round = 0; round < 60; ++round) {
        e->tracks().setTrackCount(1 + round % 8);
        e->tracks().setSelected(round % 8);
        for (int i = 0; i < 8; ++i) {
            Track& v = e->tracks().track(i);
            v.forEachGroup([&](const char*, ParamOwner& m) {
                for (int p = 0; p < m.paramCount(); ++p) m.setParam(p, round % 2 ? m.paramInfo(p).max : m.paramInfo(p).min);
            });
            v.seq().setStep(round % 32, {true, 60, 100, 0.5f});
            e->pushMidi(noteOnEvent(i, 60 + round % 12, 100));
        }
        if (round % 20 == 19) e->panic();
        float s = 0.f;
        while (e->scope().pop(s)) CHECK(std::isfinite(s));
    }
    stop = true;
    audio.join();
    CHECK(e->takeOutputPeak() <= 1.f);
}

TEST_CASE("wav files are complete, and impossible ones are refused") {
    const TempDir dir("wav");
    const std::vector<float> x(200, 0.25f);
    const auto path = dir.path() / "x.wav";
    CHECK(writeWav(path.string(), x.data(), 100, 2, 48000));
    CHECK(std::filesystem::file_size(path) == 44 + 800);
    CHECK_FALSE(writeWav((dir.path() / "none" / "x.wav").string(), x.data(), 100, 2, 48000));
    CHECK_FALSE(writeWav(path.string(), x.data(), 0, 2, 48000));
}
