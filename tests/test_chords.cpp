// SPDX-License-Identifier: GPL-3.0-or-later
// Tracks that play several notes at once, and patterns with several rows.
#include "doctest.h"
#include "helpers.h"
#include "presets/preset_store.h"

#include <complex>
#include <set>

using namespace synth;
using namespace test;

namespace {
/// A plain sine through open filters, so that a note is one line in the spectrum.
Voice& sineTrack(AudioEngine& e, int notes) {
    Voice& v = e.voices().voice(0);
    v.osc().setParam(Oscillator::PWave, 0.f);
    v.filters().setParam(FilterBank::PLpCut, 20000.f);
    v.filters().setParam(FilterBank::PLpRes, 0.f);
    v.env().setParam(Envelope::PAttack, 0.005f);
    v.env().setParam(Envelope::PSustain, 1.f);
    v.env().setParam(Envelope::PRelease, 0.05f);
    v.amp().setParam(Amp::PVelSens, 0.f);
    v.notes().setParam(NoteSettings::PNotes, static_cast<float>(notes));
    return v;
}
float hzOf(int note) { return 440.f * std::pow(2.f, static_cast<float>(note - 69) / 12.f); }
/// How much of one note is in a sound.
float levelOf(const std::vector<float>& stereo, int note) {
    const std::vector<float> x = leftOf(stereo);
    std::complex<double> sum = 0;
    const double w = 6.283185307179586 * static_cast<double>(hzOf(note)) / static_cast<double>(kRate), n = static_cast<double>(x.size());
    for (std::size_t i = 0; i < x.size(); ++i)
        sum += static_cast<double>(x[i]) * (0.5 - 0.5 * std::cos(6.283185307179586 * static_cast<double>(i) / n)) * std::polar(1.0, -w * static_cast<double>(i));
    return static_cast<float>(4.0 * std::abs(sum) / n);
}
std::set<int> shown(const Voice& v) {
    std::set<int> notes;
    for (int n = 0; n < 128; ++n)
        if (v.showsNote(n)) notes.insert(n);
    return notes;
}
std::vector<MidiEvent> chord(std::vector<int> notes) {
    std::vector<MidiEvent> events;
    for (const int n : notes) events.push_back(noteOnEvent(0, n, 100));
    return events;
}
}  // namespace

TEST_CASE("a track with several notes plays chords, and each key lets go of its own note") {
    auto e = makeEngine();
    e->clock().setPlaying(false);
    Voice& v = sineTrack(*e, 3);
    render(*e, 9600, chord({60, 64, 67}));
    CHECK(shown(v) == std::set<int>{60, 64, 67});
    auto sound = render(*e, 24000);
    for (const int n : {60, 64, 67}) CHECK(levelOf(sound, n) > 0.1f);
    CHECK(levelOf(sound, 62) < 0.01f);

    render(*e, 9600, {noteOffEvent(0, 64)});
    CHECK(shown(v) == std::set<int>{60, 67});
    sound = render(*e, 24000);
    CHECK(levelOf(sound, 60) > 0.1f);
    CHECK(levelOf(sound, 64) < 0.002f);
    CHECK(levelOf(sound, 67) > 0.1f);

    render(*e, 24000, {noteOffEvent(0, 60), noteOffEvent(0, 67)});
    CHECK(shown(v).empty());
    CHECK_FALSE(v.active());
}

TEST_CASE("one note at a time stays one note at a time") {
    auto e = makeEngine();
    Voice& v = sineTrack(*e, 1);
    render(*e, 9600, chord({60, 64, 67}));
    CHECK(shown(v) == std::set<int>{67});
    CHECK(v.activeNotes() == 1);
    render(*e, 256, {noteOffEvent(0, 67)});
    CHECK(shown(v) == std::set<int>{64});  // back to the key that is still down
}

TEST_CASE("when all notes are taken, the new one replaces a fading one, or else the oldest, without a click") {
    auto e = makeEngine();
    e->clock().setPlaying(false);
    Voice& v = sineTrack(*e, 2);
    v.env().setParam(Envelope::PRelease, 1.f);
    render(*e, 9600, {noteOnEvent(0, 48, 100)});
    render(*e, 9600, {noteOnEvent(0, 52, 100)});
    const float smooth = biggestStep(leftOf(render(*e, 9600)));
    const auto replaced = leftOf(render(*e, 9600, {noteOnEvent(0, 55, 100)}));
    CHECK(shown(v) == std::set<int>{52, 55});
    CHECK(biggestStep(replaced) < 1.6f * smooth);
    CHECK(v.activeNotes() == 2);

    render(*e, 2400, {noteOffEvent(0, 55)});  // fades for a second
    render(*e, 2400, {noteOnEvent(0, 60, 100)});
    CHECK(shown(v) == std::set<int>{52, 60});
    render(*e, 2400, {noteOnEvent(0, 60, 100)});  // the same key again doesn't take a second place
    CHECK(shown(v) == std::set<int>{52, 60});
    CHECK(v.activeNotes() == 2);
}

TEST_CASE("the number of notes can change while keys are down, and nothing hangs") {
    auto e = makeEngine();
    e->clock().setPlaying(false);
    Voice& v = sineTrack(*e, 4);
    render(*e, 4800, chord({60, 64, 67, 71}));
    v.notes().setParam(NoteSettings::PNotes, 1.f);
    render(*e, 24000);
    CHECK(shown(v) == std::set<int>{71});
    CHECK(v.activeNotes() == 1);
    v.notes().setParam(NoteSettings::PNotes, 5.f);
    render(*e, 4800, {noteOnEvent(0, 74, 100)});
    CHECK(shown(v) == std::set<int>{71, 74});
    render(*e, 24000, {noteOffEvent(0, 60), noteOffEvent(0, 64), noteOffEvent(0, 67), noteOffEvent(0, 71), noteOffEvent(0, 74)});
    CHECK_FALSE(v.active());
    CHECK(peak(render(*e, 256)) < 1.0e-4f);
}

TEST_CASE("the pedal holds a chord, and Panic ends it") {
    auto e = makeEngine();
    Voice& v = sineTrack(*e, 4);
    render(*e, 4800, {MidiEvent{0xB0, 64, 127}, noteOnEvent(0, 60, 100), noteOnEvent(0, 64, 100), noteOffEvent(0, 60), noteOffEvent(0, 64)});
    CHECK(shown(v) == std::set<int>{60, 64});
    render(*e, 4800, {MidiEvent{0xB0, 64, 0}});
    CHECK(shown(v).empty());
    render(*e, 4800, chord({60, 64, 67}));
    e->panic();
    render(*e, 24000);
    CHECK(shown(v).empty());
    CHECK_FALSE(v.active());
}

TEST_CASE("a chord is louder than a note, but not as much as its notes together") {
    auto e = makeEngine();
    sineTrack(*e, 8).amp().setParam(Amp::PGain, -18.f);  // far below the limiter
    render(*e, 9600, {noteOnEvent(0, 48, 100)});
    const float one = rms(render(*e, 24000));
    render(*e, 9600, chord({52, 55, 59, 62, 65, 69, 72}));
    const float eight = rms(render(*e, 24000));
    CHECK(eight > 1.3f * one);
    CHECK(eight < 2.1f * one);  // eight notes alone would add up to 2.8 times as much
}

TEST_CASE("the copies of a track all follow its settings") {
    auto e = makeEngine();
    e->clock().setPlaying(false);
    Voice& v = sineTrack(*e, 3);
    render(*e, 9600, chord({60, 64, 67}));
    v.osc().setParam(Oscillator::POctave, 1.f);
    render(*e, 9600);
    const auto sound = render(*e, 24000);
    for (const int n : {60, 64, 67}) {
        CHECK(levelOf(sound, n) < 0.01f);
        CHECK(levelOf(sound, n + 12) > 0.1f);
    }
}

TEST_CASE("a step plays all its rows, and rows without a note of the track keep still and are kept") {
    auto e = makeEngine();
    Voice& v = sineTrack(*e, 3);
    Sequencer& seq = v.seq();
    seq.setParam(Sequencer::PLength, 1.f);
    seq.setParam(Sequencer::PRate, 0.f);
    const std::array<int, 5> notes{48, 52, 55, 59, 62};
    for (int row = 0; row < 5; ++row) seq.setStep(0, {true, static_cast<uint8_t>(notes[static_cast<std::size_t>(row)]), 100, 0.5f}, row);
    seq.setParam(Sequencer::POn, 1.f);
    CHECK(seq.usedRows() == 5);
    render(*e, 4800);
    CHECK(shown(v) == std::set<int>{48, 52, 55});
    render(*e, 24000 - 4800 - 2400);  // the gate is half a step
    CHECK(shown(v).empty());
    render(*e, 4800);
    CHECK(shown(v) == std::set<int>{48, 52, 55});
    v.notes().setParam(NoteSettings::PNotes, 5.f);
    render(*e, 24000);
    CHECK(shown(v) == std::set<int>{48, 52, 55, 59, 62});  // as it was before the rows were silent
    v.notes().setParam(NoteSettings::PNotes, 1.f);
    render(*e, 24000);
    CHECK(shown(v) == std::set<int>{48});
    CHECK(seq.usedRows() == 5);
}

TEST_CASE("rows with different lengths, ties and the same note twice end when they should") {
    auto e = makeEngine();
    Voice& v = sineTrack(*e, 3);
    Sequencer& seq = v.seq();
    seq.setParam(Sequencer::PLength, 2.f);
    seq.setParam(Sequencer::PRate, 0.f);
    seq.setStep(0, {true, 48, 100, 1.f}, 0);   // tied to the next step
    seq.setStep(0, {true, 60, 100, 0.2f}, 1);
    seq.setStep(0, {true, 60, 100, 0.7f}, 2);  // the same note, longer
    seq.setStep(1, {true, 50, 100, 0.5f}, 0);
    seq.setParam(Sequencer::POn, 1.f);
    render(*e, 12000);  // half of the first step
    CHECK(shown(v) == std::set<int>{48, 60});
    render(*e, 9600);
    CHECK(shown(v) == std::set<int>{48});
    render(*e, 7200);
    CHECK(shown(v) == std::set<int>{50});
    seq.setParam(Sequencer::POn, 0.f);
    render(*e, 24000);
    CHECK_FALSE(v.active());
}

TEST_CASE("the arpeggiator takes the chord of a step apart") {
    auto e = makeEngine();
    Voice& v = sineTrack(*e, 3);
    Sequencer& seq = v.seq();
    seq.setParam(Sequencer::PLength, 2.f);
    seq.setParam(Sequencer::PRate, 0.f);  // four notes of the arpeggio in each step
    const std::array<std::array<int, 3>, 2> chords{{{48, 52, 55}, {53, 57, 60}}};
    for (int i = 0; i < 2; ++i)
        for (int row = 0; row < 3; ++row)
            seq.setStep(i, {true, static_cast<uint8_t>(chords[static_cast<std::size_t>(i)][static_cast<std::size_t>(row)]), 100, 0.5f}, row);
    seq.setParam(Sequencer::POn, 1.f);
    v.arp().setParam(Arpeggiator::POn, 1.f);
    std::vector<int> played;
    for (int k = 0; k < 8; ++k) {
        render(*e, 2000);
        played.push_back(v.soundingNote());
        CHECK(shown(v).size() == 1);
        render(*e, 4000);
    }
    CHECK(played == std::vector<int>{48, 52, 55, 48, 53, 57, 60, 53});
}

TEST_CASE("chords are recorded into the rows of a step") {
    auto e = makeEngine();
    e->clock().setPlaying(false);
    Voice& v = sineTrack(*e, 3);
    Sequencer& seq = v.seq();
    for (int row = 0; row < 3; ++row) seq.setStep(0, {true, 30, 100, 0.5f}, row);  // what was there goes
    const auto notesAt = [&](int i) {
        std::vector<int> notes;
        for (int row = 0; row < kSeqRows; ++row)
            if (seq.step(i, row).on) notes.push_back(seq.step(i, row).note);
        return notes;
    };
    e->recordSteps(0, true);
    render(*e, 256, chord({60, 64}));
    CHECK(seq.cursor() == 0);  // the chord isn't finished while a key is down
    render(*e, 256, {noteOffEvent(0, 60)});
    render(*e, 256, {noteOffEvent(0, 64)});
    CHECK(seq.cursor() == 1);
    CHECK(notesAt(0) == std::vector<int>{60, 64});
    render(*e, 256, chord({50, 53, 57, 60}));  // one more than the track plays
    CHECK(notesAt(1) == std::vector<int>{60, 53, 57});
    seq.enterRest();
    render(*e, 256, {noteOffEvent(0, 50), noteOffEvent(0, 53), noteOffEvent(0, 57), noteOffEvent(0, 60)});
    CHECK(seq.cursor() == 2);  // Rest moved it on already
    CHECK(notesAt(1).empty());

    // While it plays, the keys near one step make its chord, and how long each is held is its gate.
    seq.clearSteps();
    seq.setParam(Sequencer::POn, 1.f);
    seq.setParam(Sequencer::PRate, 0.f);
    e->clock().restart();
    render(*e, 24000 + 2400);
    render(*e, 2400, chord({60, 64, 67}));
    render(*e, 9600, {noteOffEvent(0, 64)});
    render(*e, 24000, {noteOffEvent(0, 60), noteOffEvent(0, 67)});
    CHECK(notesAt(1) == std::vector<int>{60, 64, 67});
    CHECK(seq.step(1, 0).gate == doctest::Approx(0.5f).epsilon(0.05));
    CHECK(seq.step(1, 1).gate == doctest::Approx(0.1f).epsilon(0.05));
    CHECK(notesAt(0).empty());
    CHECK(notesAt(2).empty());
}

TEST_CASE("a new note in a further row goes with the chord below it") {
    Sequencer seq;
    seq.setStep(3, {true, 57, 90, 0.8f});
    for (int row = 1; row < 4; ++row) seq.toggleStep(3, row);
    CHECK(seq.step(3, 1) == SeqStep{true, 61, 90, seq.step(3, 0).gate});
    CHECK(seq.step(3, 2).note == 64);
    CHECK(seq.step(3, 3).note == 69);
    seq.setStep(3, {true, 60, 90, 0.8f}, 1);
    seq.toggleStep(3, 1);
    seq.toggleStep(3, 1);
    CHECK(seq.step(3, 1).note == 60);  // it keeps what it was set to
    seq.moveStep(3, 5, false, 1);
    CHECK(seq.step(5, 1).note == 60);
    CHECK(seq.step(3, 0).on);  // only that row moved
    CHECK_FALSE(seq.step(3, 1).on);
}

TEST_CASE("setups keep the number of notes and the chords, and presets leave the number alone") {
    const TempDir user("chords");
    PresetStore s(SYNTH_PRESET_DIR, user.path());
    auto e = makeEngine();
    s.clear(*e);
    Voice& v = e->voices().voice(0);
    v.notes().setParam(NoteSettings::PNotes, 5.f);
    for (int row = 0; row < 7; ++row) v.seq().setStep(2, {true, static_cast<uint8_t>(40 + row), 77, 0.3f}, row);
    REQUIRE(s.saveSetup(*e, "Mine", false) == PresetResult::Ok);
    const std::string before = dumpSetup(*e);

    REQUIRE(s.load(*e, 0, "House Piano") == PresetResult::Ok);
    CHECK(v.noteCount() == 5);
    CHECK(v.seq().usedRows() == 7);
    REQUIRE(s.load(*e, 0, "Init", true) == PresetResult::Ok);  // from scratch
    CHECK(v.noteCount() == 1);
    CHECK(v.seq().usedRows() == 1);
    v.notes().setParam(NoteSettings::PNotes, 3.f);
    CHECK_FALSE(s.edited(*e, 0));  // it belongs to the track, so there is nothing to save in the preset

    REQUIRE(s.loadSetup(*e, "Mine") == PresetResult::Ok);
    CHECK(v.noteCount() == 5);
    CHECK(v.seq().step(2, 6).note == 46);
    CHECK(dumpSetup(*e) == before);
    REQUIRE(applySetup(*e, R"({"name":"old","voices":1,"voice":[{}]})"));
    CHECK(v.noteCount() == 1);
    REQUIRE(applySetup(*e, R"({"name":"odd","voices":1,"voice":[{"notes":{"count":99},"seq":{"steps":[{"chord":[1,null,{"on":true,"note":300}]},{"chord":"x"}]}}]})"));
    CHECK(v.noteCount() == kMaxNotes);
    CHECK(v.seq().step(0, 3).on);
    CHECK(v.seq().step(0, 3).note <= 127);
}

TEST_CASE("chords on all tracks need no memory while they play, and stay within limits") {
    auto e = makeEngine();
    e->voices().setVoiceCount(kMaxVoices);
    e->voices().setRouting(Routing::Layered);
    e->clock().setPlaying(true);
    for (int i = 0; i < kMaxVoices; ++i) {
        Voice& v = e->voices().voice(i);
        v.notes().setParam(NoteSettings::PNotes, 8.f);
        v.seq().setParam(Sequencer::POn, 1.f);
        for (int k = 0; k < 32; ++k)
            for (int row = 0; row < 8; ++row) v.seq().setStep(k, {true, static_cast<uint8_t>(36 + k + 5 * row), 110, 0.7f}, row);
    }
    std::vector<float> out(512);
    std::vector<MidiEvent> keys = chord({40, 44, 47, 51, 55, 58, 62, 65, 69});
    e->process(out.data(), 256, keys.data(), static_cast<int>(keys.size()));
    trappedAllocations = 0;
    float loudest = 0.f;
    for (int k = 0; k < 200; ++k) {
        for (int i = 0; i < kMaxVoices; ++i) e->voices().voice(i).notes().setParam(NoteSettings::PNotes, static_cast<float>(1 + (k / 20 + i) % 8));
        allocationTrap = true;
        e->process(out.data(), 256, nullptr, 0);
        allocationTrap = false;
        loudest = std::max(loudest, peak(out));
    }
    CHECK(trappedAllocations == 0);
    CHECK(loudest > 0.05f);
    CHECK(loudest <= 1.f);
}
