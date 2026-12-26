// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "helpers.h"

using namespace synth;
using namespace test;

namespace {
HeldNotes chord(std::vector<int> notes) {
    HeldNotes h;
    for (int n : notes) h = withNote(h, static_cast<uint8_t>(n), 100, kHeldByKey);
    return h;
}
std::vector<int> arpRun(ArpPattern p, const HeldNotes& h, int octaves, int steps) {
    std::vector<int> out;
    for (int s = 0; s < steps; ++s) out.push_back(arpNote(h, p, octaves, static_cast<uint32_t>(s), 0).note);
    return out;
}
/// Sample positions where a new note starts, found in the track's gate-like envelope.
std::vector<int> onsets(AudioEngine& e, int frames, std::vector<MidiEvent> first = {}) {
    std::vector<int> out;
    bool was = false;
    std::vector<float> buf(32);
    for (int at = 0; at < frames; at += 16) {
        e.process(buf.data(), 16, at == 0 ? first.data() : nullptr, at == 0 ? static_cast<int>(first.size()) : 0);
        const bool now = e.tracks().track(0).soundingNote() >= 0;
        if (now && !was) out.push_back(at);
        was = now;
    }
    return out;
}
}  // namespace

TEST_CASE("held notes: last note first, one entry per note, oldest dropped when full") {
    HeldNotes h = chord({60, 64, 60});
    CHECK(h.count == 2);
    CHECK(h.newest().note == 60);
    for (int n = 0; n < 40; ++n) h = withNote(h, static_cast<uint8_t>(n), 1, kHeldByKey);
    CHECK(h.count == HeldNotes::kCapacity);
    CHECK(h.newest().note == 39);
    CHECK(h.notes[0].note == 8);
}

TEST_CASE("a note held by key and sequencer needs both to let go") {
    HeldNotes h = withNote(chord({60}), 60, 90, kHeldBySequencer);
    h = withoutReasons(h, kHeldBySequencer, 60);
    CHECK(h.count == 1);
    CHECK(withKeyUp(h, 60, false).empty());
    CHECK(withKeyUp(h, 60, true).count == 1);  // the pedal catches it
    CHECK(withoutReasons(withKeyUp(h, 60, true), kHeldByPedal).empty());
}

TEST_CASE("chords are built on every held note") {
    const auto notes = [](const HeldNotes& h) {
        std::vector<int> out;
        for (int i = 0; i < h.count; ++i) out.push_back(h.notes[static_cast<std::size_t>(i)].note);
        return out;
    };
    CHECK(notes(withChords(chord({60, 64}), 0)) == std::vector<int>{60, 64});
    CHECK(notes(withChords(chord({60}), 5)) == std::vector<int>{60, 63, 67, 70});
    CHECK(notes(withChords(chord({60, 64}), 2)) == std::vector<int>{60, 64, 67, 68, 71});  // each note once
    CHECK(notes(withChords(chord({125}), 4)) == std::vector<int>{125});                    // never past 127
    CHECK(withChords({}, 3).empty());
    HeldNotes many;
    for (int i = 0; i < HeldNotes::kCapacity; ++i) many = withNote(many, static_cast<uint8_t>(3 * i), 100, 1);
    CHECK(withChords(many, 4).count == HeldNotes::kCapacity);
}

TEST_CASE("steps trade places or are copied") {
    Sequencer seq;
    seq.setStep(1, {true, 40, 90, 0.7f});
    seq.setStep(5, {true, 50, 80, 0.5f});
    seq.moveStep(1, 2, false);
    CHECK_FALSE(seq.step(1).on);
    CHECK(seq.step(2).note == 40);
    CHECK(seq.step(2).gate == doctest::Approx(0.7f));
    seq.moveStep(2, 5, false);
    CHECK(seq.step(5).note == 40);
    CHECK(seq.step(2).note == 50);
    seq.moveStep(5, 9, true);
    CHECK(seq.step(5).note == 40);
    CHECK(seq.step(9).note == 40);
    seq.moveStep(9, 9, false);
    CHECK(seq.step(9).on);
}

TEST_CASE("arpeggiator patterns") {
    const HeldNotes h = chord({67, 60, 64});  // played out of order
    CHECK(arpRun(ArpPattern::Up, h, 1, 4) == std::vector<int>{60, 64, 67, 60});
    CHECK(arpRun(ArpPattern::Down, h, 1, 4) == std::vector<int>{67, 64, 60, 67});
    CHECK(arpRun(ArpPattern::UpDown, h, 1, 6) == std::vector<int>{60, 64, 67, 64, 60, 64});
    CHECK(arpRun(ArpPattern::AsPlayed, h, 1, 4) == std::vector<int>{67, 60, 64, 67});
    CHECK(arpRun(ArpPattern::Up, h, 2, 7) == std::vector<int>{60, 64, 67, 72, 76, 79, 60});
    CHECK(arpRun(ArpPattern::UpDown, chord({60}), 1, 3) == std::vector<int>{60, 60, 60});
    CHECK(arpRun(ArpPattern::Up, chord({120}), 4, 4) == std::vector<int>{120, 120, 120, 120});  // never past 127
    CHECK(arpNote({}, ArpPattern::Up, 1, 0, 0).velocity == 0);
}

TEST_CASE("sequencer directions") {
    const auto positions = [](SeqDirection d) {
        std::vector<int> p;
        for (uint32_t c = 0; c < 7; ++c) p.push_back(seqPosition(d, c, 4, 0));
        return p;
    };
    CHECK(positions(SeqDirection::Forward) == std::vector<int>{0, 1, 2, 3, 0, 1, 2});
    CHECK(positions(SeqDirection::Reverse) == std::vector<int>{3, 2, 1, 0, 3, 2, 1});
    CHECK(positions(SeqDirection::PingPong) == std::vector<int>{0, 1, 2, 3, 2, 1, 0});
    CHECK(seqPosition(SeqDirection::PingPong, 5, 1, 0) == 0);
    int hits[4]{};
    uint32_t rng = 1;
    for (int i = 0; i < 4000; ++i) ++hits[seqPosition(SeqDirection::Random, 0, 4, rng = nextRandom(rng))];
    for (int h : hits) CHECK(h > 800);
}

TEST_CASE("a sequencer step survives packing") {
    const SeqStep s = unpackStep(packStep({true, 72, 99, 0.35f}));
    CHECK(s.on);
    CHECK(s.note == 72);
    CHECK(s.vel == 99);
    CHECK(s.gate == doctest::Approx(0.35f));
    CHECK(unpackStep(packStep({false, 200, 0, 9.f})).note == 127);
}

TEST_CASE("the step grid never skips or repeats, whatever the block size") {
    for (const double swing : {0.0, 0.33, 0.75}) {
        double at = 0.0;
        int64_t next = 0;
        for (int block = 0; block < 5000; ++block) {
            const double end = at + 0.0137;
            for (int64_t k = firstGridStep(at, 0.25, swing); gridBeat(k, 0.25, swing) < end; ++k) CHECK(k == next++);
            at = end;
        }
        CHECK(next > 200);
    }
}

TEST_CASE("the sequencer plays by itself, on time, at any block size") {
    auto e = makeEngine();
    Sequencer& seq = e->tracks().track(0).seq();
    seq.setParam(Sequencer::POn, 1.f);
    seq.setParam(Sequencer::PLength, 4.f);
    seq.setStep(0, {true, 60, 100, 0.5f});
    seq.setStep(2, {true, 64, 100, 0.5f});
    // 1/16 at 120 BPM is 6000 samples; every second step plays.
    const auto on = onsets(*e, 60000);
    REQUIRE(on.size() == 5);
    for (std::size_t i = 0; i < on.size(); ++i) CHECK(std::abs(on[i] - static_cast<int>(i) * 12000) <= 16);
    e->clock().setPlaying(false);
    render(*e, 192000);
    CHECK_FALSE(e->tracks().track(0).active());
}

TEST_CASE("swing moves every second step") {
    auto e = makeEngine();
    Sequencer& seq = e->tracks().track(0).seq();
    seq.setParam(Sequencer::POn, 1.f);
    seq.setParam(Sequencer::PSwing, 0.5f);
    for (int i = 0; i < 16; ++i) seq.setStep(i, {true, 60, 100, 0.2f});
    const auto on = onsets(*e, 23000);
    REQUIRE(on.size() == 4);
    CHECK(std::abs(on[1] - 9000) <= 16);
    CHECK(std::abs(on[2] - 12000) <= 16);
    CHECK(std::abs(on[3] - 21000) <= 16);
}

TEST_CASE("the arpeggiator plays held keys, stops with them, and holds when told") {
    auto e = makeEngine();
    Track& v = e->tracks().track(0);
    v.arp().setParam(Arpeggiator::POn, 1.f);
    CHECK(onsets(*e, 23000, {noteOnEvent(0, 60, 100), noteOnEvent(0, 64, 100)}).size() == 4);
    onsets(*e, 48000, {noteOffEvent(0, 60), noteOffEvent(0, 64)});
    CHECK(onsets(*e, 23000).empty());

    v.arp().setParam(Arpeggiator::PHold, 1.f);
    onsets(*e, 4800, {noteOnEvent(0, 60, 100), noteOffEvent(0, 60)});
    CHECK(onsets(*e, 23000).size() >= 4);
    v.arp().setParam(Arpeggiator::PHold, 0.f);
    onsets(*e, 23000);
    CHECK(onsets(*e, 23000).empty());
}

TEST_CASE("the arpeggiator works while the transport is stopped") {
    auto e = makeEngine();
    e->clock().setPlaying(false);
    e->tracks().track(0).arp().setParam(Arpeggiator::POn, 1.f);
    CHECK(onsets(*e, 23000, {noteOnEvent(0, 60, 100)}).size() == 4);
}

TEST_CASE("the last note wins, and releasing it goes back") {
    Track v;
    v.prepare(kRate, 256);
    v.handleMidi(noteOnEvent(0, 60, 100));
    v.handleMidi(noteOnEvent(0, 64, 100));
    CHECK(v.osc().note() == 64.f);
    v.handleMidi(noteOffEvent(0, 64));
    CHECK(v.osc().note() == 60.f);
    v.handleMidi(noteOffEvent(0, 60));
    CHECK(v.env().stage() == Envelope::Stage::Release);
}

TEST_CASE("legato slides without restarting the envelope; retrigger restarts it") {
    for (const bool legato : {false, true}) {
        Track v;
        v.prepare(kRate, 256);
        v.notes().setParam(NoteSettings::PTrigger, legato ? 1.f : 0.f);
        v.handleMidi(noteOnEvent(0, 60, 100));
        std::vector<float> l(256), r(256);
        for (int i = 0; i < 100; ++i) v.process(l.data(), r.data(), 256, {});
        v.handleMidi(noteOnEvent(0, 72, 100));
        CHECK((v.env().stage() == Envelope::Stage::Attack) == !legato);
    }
}

TEST_CASE("lifting the pedal goes back to the key that is still down") {
    Track v;
    v.prepare(kRate, 256);
    const auto pedal = [](int value) { return MidiEvent{0xB0, 64, static_cast<uint8_t>(value)}; };
    v.handleMidi(noteOnEvent(0, 60, 100));
    v.handleMidi(pedal(127));
    v.handleMidi(noteOnEvent(0, 67, 100));
    v.handleMidi(noteOffEvent(0, 67));
    CHECK(v.osc().note() == 67.f);
    v.handleMidi(pedal(0));
    CHECK(v.osc().note() == 60.f);
    CHECK(v.env().stage() == Envelope::Stage::Attack);  // still held
}

TEST_CASE("the clock starts at beat 0 by itself, and where the host says in a plugin") {
    Clock c;
    c.setBpm(120.f);
    CHECK(c.advance(24000, 48000.f).start == 0.0);
    CHECK(c.advance(24000, 48000.f).start == doctest::Approx(1.0));
    c.setPlaying(false);
    c.advance(24000, 48000.f);
    c.setPlaying(true);
    CHECK(c.advance(24000, 48000.f).start == 0.0);
    c.setPlaying(false);
    c.advance(24000, 48000.f);
    c.setPlaying(true);
    c.syncTo(17.5);
    const BeatSpan span = c.advance(24000, 48000.f);
    CHECK(span.restarted);
    CHECK(span.start == 17.5);
}
