// SPDX-License-Identifier: GPL-3.0-or-later
// Recording the mix and single tracks to files, and playing the mix back.
#include "control/targets.h"
#include "core/files.h"
#include "doctest.h"
#include "helpers.h"
#include "presets/preset_store.h"
#include "engine/wav_writer.h"
#include "tape/recorder.h"

#include <cstring>
#include <fstream>
#include <thread>

using namespace synth;
using namespace test;

namespace {
/// An engine with a recorder that writes into a folder of its own.
struct Studio {
    Studio() {
        engine->clock().setPlaying(false);
        engine->attach(&tape);
        tape.setMixFormat(mix());
    }
    ~Studio() { engine->attach(nullptr); }
    RecordFormat mix(int bits = 32) const { return {true, false, bits, folder.path().string()}; }
    /// Render without getting ahead of the thread that writes and reads files.
    std::vector<float> run(int frames, std::vector<MidiEvent> events = {}) {
        std::vector<float> all;
        for (int at = 0; at < frames; at += 48000) {
            const auto part = render(*engine, std::min(48000, frames - at), at == 0 ? events : std::vector<MidiEvent>{});
            all.insert(all.end(), part.begin(), part.end());
            tape.settle();
        }
        return all;
    }
    std::vector<Recording> files(const char* ending) const { return listRecordings(folder.path(), ending); }
    std::string messages() {
        std::string out;
        while (const auto m = tape.takeMessage()) out += *m + "\n";
        return out;
    }
    TempDir folder{"tape"};
    std::unique_ptr<AudioEngine> engine = makeEngine();
    Recorder tape;
};

std::vector<float> readWav(const std::filesystem::path& path) {
    auto r = WavReader::open(path);
    REQUIRE(r);
    std::vector<float> x(static_cast<std::size_t>(2 * r->frames()));
    CHECK(r->read(x) == r->frames());
    return x;
}
std::vector<uint8_t> bytesOf(const std::filesystem::path& path) {
    const std::string s = readTextFile(path).value_or("");
    return {s.begin(), s.end()};
}
}  // namespace

TEST_CASE("the mix is recorded exactly as it is heard, and plays back exactly") {
    Studio s;
    s.engine->tracks().setTrackCount(2);
    s.engine->tracks().mixer().setTrackPan(1, 0.7f);
    s.engine->metronome().setOn(true);
    s.run(1000, {noteOnEvent(0, 57, 100)});
    s.tape.recordMix(true);
    CHECK(s.tape.recordingMix());
    auto heard = s.run(20000, {noteOnEvent(1, 64, 90)});
    const auto more = s.run(20000, {noteOffEvent(0, 57), noteOffEvent(1, 64)});
    heard.insert(heard.end(), more.begin(), more.end());
    CHECK(s.tape.mixSeconds() == doctest::Approx(40000. / 48000.));
    s.tape.recordMix(false);
    s.run(256);
    REQUIRE(s.files(".wav").size() == 1);
    CHECK(s.files(".mid").empty());
    CHECK(s.files(".wav")[0].name.ends_with("-mix"));
    CHECK(s.messages().find("Saved") != std::string::npos);
    CHECK(readWav(s.files(".wav")[0].path) == heard);

    CHECK(s.tape.chosen() == s.files(".wav")[0].path);
    CHECK(s.tape.length() == doctest::Approx(40000. / 48000.));
    const auto drawn = s.tape.picture(10);
    CHECK(*std::max_element(drawn.begin(), drawn.end()) == doctest::Approx(peak(heard)).epsilon(0.01));
    s.run(96000);  // every tail is over
    s.engine->metronome().setOn(false);
    s.tape.play();
    CHECK(s.tape.playing());
    auto again = s.run(40000);
    CHECK_FALSE(s.tape.playing());
    float off = 0.f;
    REQUIRE(again.size() == heard.size());
    for (std::size_t i = 0; i < heard.size(); ++i) off = std::max(off, std::fabs(again[i] - heard[i]));
    CHECK(off < 1.0e-6f);  // the limiter may round the loudest samples once more
    CHECK(s.tape.position() == doctest::Approx(s.tape.length()));

    // At the end, Play starts over. In the middle, it goes on where it stopped.
    s.tape.play();
    s.tape.settle();
    s.run(256);
    s.tape.settle();
    s.run(10000);
    s.tape.pause();
    s.run(4800);
    const double at = s.tape.position();
    CHECK(at > 0.15);
    CHECK(at < 0.3);
    CHECK(peak(s.run(4800)) < 1.0e-4f);
    s.tape.seek(0.5);
    s.tape.settle();
    s.run(256);  // the audio thread lets go of what was queued, and then the new place is read
    CHECK(s.tape.position() == doctest::Approx(0.5 * s.tape.length()).epsilon(0.01));
}

TEST_CASE("starting, stopping and jumping in a recording never clicks") {
    Studio s;
    std::vector<float> tone = sine(220.f, 96000, 0.5f), stereo;
    for (const float x : tone) stereo.insert(stereo.end(), {x, x});
    const auto path = s.folder.path() / "2026-01-01T000000-tone.wav";
    REQUIRE(writeWav(path.string(), stereo.data(), 96000, 2, 48000));
    s.tape.choose(path);
    s.tape.settle();
    s.run(256);
    s.tape.settle();
    s.tape.play();
    std::vector<float> all = leftOf(s.run(9777));
    const auto add = [&](int frames) {
        const auto x = leftOf(s.run(frames));
        all.insert(all.end(), x.begin(), x.end());
    };
    s.tape.pause();
    add(1000);
    s.tape.play();
    add(5000);
    s.tape.seek(0.8);
    s.tape.settle();
    add(5000);
    s.tape.seek(0.1);
    s.tape.settle();
    add(3000);
    CHECK(biggestStep(all) < 2.f * biggestStep(tone));
    CHECK(rms(all) > 0.1f);
}

TEST_CASE("a track is saved as MIDI, WAV or both, in its own quality and folder") {
    Studio s;
    s.engine->tracks().setTrackCount(3);
    const TempDir other("tape-other");
    s.tape.setTrackFormat(0, {true, false, 16, s.folder.path().string()}, "track 1 Pluck/It");
    s.tape.setTrackFormat(1, {true, true, 24, other.path().string()}, "track 2 Bass");
    s.tape.setTrackFormat(2, {false, true, 24, s.folder.path().string()}, "track 3 Keys");
    s.engine->tracks().mixer().setMuted(1, true);  // the mixer doesn't matter for a single track
    for (int v = 0; v < 3; ++v) {
        s.engine->tracks().track(v).looper().setFilling(false);
        s.engine->record(v, true);
    }
    CHECK_FALSE(s.engine->clock().playing());
    s.run(24000, {noteOnEvent(0, 60, 100), noteOnEvent(1, 40, 80), noteOnEvent(2, 72, 60)});
    CHECK(s.tape.recordingTrack(1));
    s.run(24000, {noteOffEvent(0, 60), noteOffEvent(1, 40), noteOffEvent(2, 72)});
    for (int v = 0; v < 3; ++v) s.engine->record(v, false);
    s.run(256);
    CHECK_FALSE(s.tape.recordingTrack(1));
    CHECK(s.engine->tracks().track(0).looper().size() == 0);

    const auto wavs = s.files(".wav"), mids = s.files(".mid");
    REQUIRE(wavs.size() == 1);
    REQUIRE(mids.size() == 1);
    CHECK(wavs[0].name.ends_with("-track-1-Pluck-It"));
    CHECK(std::filesystem::file_size(wavs[0].path) == 44 + 48000 * 4);
    const auto inOther = listRecordings(other.path(), ".wav");
    REQUIRE(inOther.size() == 1);
    CHECK(std::filesystem::file_size(inOther[0].path) == 44 + 48000 * 6);
    CHECK(rms(readWav(inOther[0].path)) > 0.01f);
    REQUIRE(listRecordings(other.path(), ".mid").size() == 1);
    CHECK(listRecordings(other.path(), ".mid")[0].name == inOther[0].name);
    const auto notes = readMidiNotes(bytesOf(mids[0].path));
    REQUIRE(notes);
    REQUIRE(notes->notes.size() == 1);
    CHECK(notes->notes[0] == LoopNote{0, kLoopTicks, 72, 60});
    CHECK(notes->beats == doctest::Approx(2.0).epsilon(0.001));
}

TEST_CASE("the MIDI file has the notes that were heard, from every source") {
    Studio s;
    AudioEngine& e = *s.engine;
    Track& v = e.tracks().track(0);
    s.tape.setTrackFormat(0, {false, true, 24, s.folder.path().string()}, "track 1");
    const auto recorded = [&](int frames, std::vector<MidiEvent> events) {
        e.record(0, true);
        s.run(frames, std::move(events));
        e.record(0, false);
        s.run(256);
        const auto notes = readMidiNotes(bytesOf(s.files(".mid").at(0).path));
        for (const Recording& r : s.files(".mid")) std::filesystem::remove(r.path);
        REQUIRE(notes);
        return notes->notes;
    };
    v.looper().setFilling(false);
    // The sequencer: a tie overlaps the next note, a short step doesn't.
    v.seq().clearSteps();
    v.seq().setStep(0, {true, 48, 100, 0.5f});
    v.seq().setStep(1, {true, 50, 90, 1.f});
    v.seq().setStep(2, {true, 52, 80, 0.5f});
    v.seq().setParam(Sequencer::POn, 1.f);
    e.clock().restart();
    auto notes = recorded(24000, {});
    REQUIRE(notes.size() == 3);
    CHECK(notes[0] == LoopNote{0, 60, 48, 100});
    CHECK(notes[1] == LoopNote{120, 120, 50, 90});
    CHECK(notes[2] == LoopNote{240, 60, 52, 80});
    v.seq().setParam(Sequencer::POn, 0.f);
    e.clock().setPlaying(false);
    s.run(4800);

    // The arpeggiator: its notes, not the chord.
    v.arp().setParam(Arpeggiator::POn, 1.f);
    s.run(256);
    notes = recorded(24000, {noteOnEvent(0, 60, 100), noteOnEvent(0, 64, 100), noteOnEvent(0, 67, 100)});
    CHECK(notes.size() >= 4);
    for (std::size_t i = 1; i < notes.size(); ++i) CHECK(notes[i].start >= notes[i - 1].start + notes[i - 1].length);
    v.arp().setParam(Arpeggiator::POn, 0.f);
    s.run(4800, {noteOffEvent(0, 60), noteOffEvent(0, 64), noteOffEvent(0, 67)});

    // Keys: overlapping ones, one that was down before the start, and one that is still down at the end.
    s.run(4800, {noteOnEvent(0, 40, 100)});
    e.record(0, true);
    s.run(12000);
    s.run(6000, {noteOnEvent(0, 43, 70)});
    notes = recorded(6000, {noteOffEvent(0, 40)});
    REQUIRE(notes.size() == 2);
    CHECK(notes[0].note == 40);
    CHECK(notes[0].start == 0);
    CHECK(std::abs(notes[0].length - 360) <= 1);
    CHECK(notes[1].note == 43);
    CHECK(std::abs(notes[1].start - 240) <= 1);
    CHECK(std::abs(notes[1].length - 240) <= 1);
}

TEST_CASE("several recordings in a row each get exactly their own sound") {
    Studio s;
    s.engine->clock().setPlaying(true);
    s.run(256, {noteOnEvent(0, 50, 100)});
    std::vector<std::vector<float>> heard;
    for (int i = 0; i < 4; ++i) {  // without waiting for the files in between
        s.tape.recordMix(true);
        heard.push_back(render(*s.engine, 3000 + 700 * i));
        s.tape.recordMix(false);
        render(*s.engine, 256);
    }
    s.tape.settle();
    auto files = s.files(".wav");
    REQUIRE(files.size() == 4);
    std::sort(files.begin(), files.end(), [](const Recording& a, const Recording& b) {
        return std::filesystem::file_size(a.path) < std::filesystem::file_size(b.path);
    });
    for (std::size_t i = 0; i < 4; ++i) CHECK(readWav(files[i].path) == heard[i]);
}

TEST_CASE("Play while recording finishes the recording and plays it") {
    Studio s;
    s.tape.recordMix(true);
    s.run(24000, {noteOnEvent(0, 60, 100)});
    s.tape.play();
    CHECK_FALSE(s.tape.recordingMix());
    s.run(256, {noteOffEvent(0, 60)});
    s.run(256);
    CHECK(s.tape.playing());
    s.tape.recordMix(true);  // and the other way round
    s.run(4800);
    CHECK_FALSE(s.tape.playing());
    s.tape.recordMix(false);
    s.run(256);
    CHECK(s.files(".wav").size() == 2);
}

TEST_CASE("a changed sample rate ends a recording cleanly and plays old ones at the right pitch") {
    Studio s;
    s.tape.recordMix(true);
    s.run(48000, {noteOnEvent(0, 69, 100)});
    s.engine->prepare(44100.f, 256);
    s.tape.settle();
    CHECK(s.files(".wav").size() == 1);
    CHECK(s.tape.recordingMix());  // it goes on in a new file
    s.run(4410);
    s.tape.recordMix(false);
    s.run(256);
    REQUIRE(s.files(".wav").size() == 2);
    auto old = s.files(".wav");
    std::sort(old.begin(), old.end(), [](const Recording& a, const Recording& b) {
        return std::filesystem::file_size(a.path) > std::filesystem::file_size(b.path);
    });
    CHECK(WavReader::open(old[0].path)->sampleRate() == 48000);
    CHECK(WavReader::open(old[1].path)->sampleRate() == 44100);
    s.tape.choose(old[0].path);
    s.tape.settle();
    s.run(256);
    s.tape.settle();
    CHECK(s.tape.length() == doctest::Approx(1.0).epsilon(0.001));
    s.tape.play();
    s.run(8820);
    CHECK(risingCrossings(leftOf(s.run(22050))) == doctest::Approx(220).epsilon(0.02));
}

TEST_CASE("recordings that can't be written or played say so") {
    Studio s;
    const auto blocked = s.folder.path() / "file";
    REQUIRE(writeTextFile(blocked, "x"));
    s.tape.setMixFormat({true, false, 24, (blocked / "below").string()});
    s.tape.recordMix(true);
    s.run(4800);
    CHECK_FALSE(s.tape.recordingMix());
    CHECK(s.messages().find("Can't record") != std::string::npos);
    s.run(256);
    s.tape.setMixFormat(s.mix());
    s.tape.recordMix(true);
    s.run(4800);
    s.tape.recordMix(false);
    s.run(256);
    CHECK(s.files(".wav").size() == 1);

    for (const std::string& bad : {std::string(), std::string("RIFF"), std::string("RIFF\0\0\0\0WAVEfmt \xff\xff\xff\xff", 20),
                                   std::string(200, '\xff'), std::string("RIFF\0\0\0\0WAVEdata\x10\0\0\0", 20)}) {
        REQUIRE(writeTextFile(s.folder.path() / "bad.wav", bad));
        s.messages();
        s.tape.choose(s.folder.path() / "bad.wav");
        s.tape.settle();
        CHECK(s.messages().find("can't be played") != std::string::npos);
        s.tape.play();
        CHECK_FALSE(s.tape.playing());
    }
}

TEST_CASE("WAV files keep the sound in every quality") {
    const TempDir dir("wavs");
    std::vector<float> x;
    for (int i = 0; i < 5000; ++i) x.push_back(0.9f * std::sin(0.01f * static_cast<float>(i)));
    x.insert(x.end(), {1.f, -1.f, 0.f, 0.f});
    for (const auto& [bits, error] : {std::pair{16, 8.0e-5f}, std::pair{24, 2.0e-7f}, std::pair{32, 0.f}}) {
        CAPTURE(bits);
        const auto path = dir.path() / (std::to_string(bits) + ".wav");
        auto w = WavWriter::create(path, 44100, bits);
        REQUIRE(w);
        CHECK(w->write(x));
        CHECK(WavReader::open(path)->frames() == 0);
        CHECK(w->update());
        CHECK(WavReader::open(path)->frames() == x.size() / 2);  // it can be played before it is finished
        CHECK_FALSE(w->clipped());
        CHECK(w->write(std::vector<float>{2.f, -2.f}));
        CHECK(w->clipped() == (bits != 32));
        CHECK(w->close());
        CHECK_FALSE(WavWriter::create(path, 44100, bits));  // no recording is ever written over
        const auto y = readWav(path);
        REQUIRE(y.size() == x.size() + 2);
        float worst = 0.f;
        for (std::size_t i = 0; i < x.size(); ++i) worst = std::max(worst, std::fabs(y[i] - x[i]));
        CHECK(worst <= error);
        CHECK(y[x.size() - 1] == 0.f);
    }
}

TEST_CASE("MIDI files survive a round trip, tempo changes and damage") {
    const std::vector<TimedMidi> events{{0, 0, 0, 0, 120.f}, {0, 0x90, 60, 100, 0.f}, {24000, 0x80, 60, 0, 0.f},
                                        {24000, 0, 0, 0, 60.f}, {48000, 0x90, 61, 5, 0.f}, {48000, 0xE0, 0, 70, 0.f},
                                        {60000, 0x90, 61, 0, 0.f}, {72000, 0x90, 62, 9, 0.f}};
    const auto file = midiFile(events, 96000, 48000.0, "Track 1");
    const auto back = readMidiNotes(file);
    REQUIRE(back);
    REQUIRE(back->notes.size() == 3);
    CHECK(back->notes[0] == LoopNote{0, 480, 60, 100});
    CHECK(back->notes[1] == LoopNote{720, 120, 61, 5});
    CHECK(back->notes[2] == LoopNote{960, 240, 62, 9});  // it was still down, so it lasts until the end
    CHECK(back->beats == doctest::Approx(2.5));
    // Several tracks, running status, an unknown chunk and a long delta.
    const std::vector<uint8_t> other{'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 1, 0, 2, 0, 96, 'X', 'X', 'X', 'X', 0, 0, 0, 1, 7,
                                     'M', 'T', 'r', 'k', 0, 0, 0, 12, 0, 0x91, 60, 64, 48, 60, 0, 0x81, 0x40, 64, 64, 1,
                                     'M', 'T', 'r', 'k', 0, 0, 0, 8, 0, 0xC0, 5, 0, 0x90, 30, 9, 0};
    const auto two = readMidiNotes(other);
    REQUIRE(two);
    REQUIRE(two->notes.size() == 3);
    uint32_t dice = 12345;
    for (int round = 0; round < 3000; ++round) {
        std::vector<uint8_t> hurt = round % 2 ? file : other;
        for (int k = 0; k < 4; ++k) {
            dice = nextRandom(dice);
            hurt[dice % hurt.size()] = static_cast<uint8_t>(dice >> 16);
        }
        dice = nextRandom(dice);
        hurt.resize(dice % (hurt.size() + 1));
        if (const auto m = readMidiNotes(hurt)) CHECK(m->notes.size() < 100);
    }
}

TEST_CASE("names and folders of recordings") {
    CHECK(recordingName(0, "track 1 Lo-fi / Beat!").substr(17) == "-track-1-Lo-fi-Beat");
    CHECK(recordingName(0, "").ends_with("-recording"));
    CHECK(recordFolder({}) == userRecordingDir());
    CHECK(recordFolder({true, false, 24, "~/x"}) == homeDir() / "x");
#ifdef _WIN32
    CHECK(recordFolder({true, false, 24, "D:/a/b"}) == "D:/a/b");
#else
    CHECK(recordFolder({true, false, 24, "/a/b"}) == "/a/b");
#endif
    CHECK(recordFolder({true, false, 24, "loose"}) == homeDir() / "loose");
    CHECK(sanitized({true, true, 7, ""}).bits == 24);
}

TEST_CASE("the recorder allocates nothing on the audio thread") {
    Studio s;
    s.tape.setTrackFormat(0, {true, true, 24, s.folder.path().string()}, "track 1");
    s.tape.recordMix(true);
    s.engine->record(0, true);
    std::vector<float> out(2048);
    const MidiEvent on = noteOnEvent(0, 60, 100);
    trappedAllocations = 0;
    allocationTrap = true;
    for (int i = 0; i < 50; ++i) s.engine->process(out.data(), 1024, i ? nullptr : &on, i ? 0 : 1);
    allocationTrap = false;
    CHECK(trappedAllocations == 0);
}

TEST_CASE("notes from a file go into the shortest loop that holds them") {
    const auto bars = [](std::initializer_list<LoopNote> notes) { return kLoopBars[fitLoop({notes, 0.0}).bars]; };
    CHECK(bars({}) == 1);
    CHECK(bars({{0, 100, 60, 1}, {3 * kLoopTicks, kLoopTicks + 50, 60, 1}}) == 1);
    CHECK(bars({{4 * kLoopTicks, 200, 60, 1}}) == 2);
    CHECK(bars({{20 * kLoopTicks, 100, 60, 1}}) == 8);
    const FittedLoop cut = fitLoop({{{0, 10, 60, 1}, {300 * kLoopTicks, 10, 61, 1}}, 0.0});
    CHECK(kLoopBars[cut.bars] == 64);
    CHECK(cut.notes.size() == 1);
}

TEST_CASE("a controller can record and play the mix") {
    Studio s;
    const ControlTargets targets(*s.engine);
    s.engine->clock().setPlaying(true);
    targets.find("mix.record")->press();
    CHECK(targets.find("mix.record")->light() == Light::On);
    s.run(9600, {noteOnEvent(0, 60, 100)});
    targets.find("mix.play")->press();
    CHECK(targets.find("mix.record")->light() == Light::Off);
    CHECK_FALSE(s.engine->clock().playing());  // or the recording and the live sound would be heard at once
    s.run(256);
    s.run(256);
    CHECK(targets.find("mix.play")->light() == Light::On);
    targets.find("mix.play")->press();
    CHECK_FALSE(s.tape.playing());
    s.engine->attach(nullptr);
    CHECK(targets.find("mix.play")->light() == Light::Dark);
    targets.find("mix.play")->press();
}

TEST_CASE("an edited recording plays as edited, and its file stays as it was") {
    Studio s;
    s.engine->tracks().mixer().setTrackPan(0, 0.5f);
    s.run(1000, {noteOnEvent(0, 57, 100)});
    s.tape.recordMix(true);
    const auto heard = s.run(48000);
    s.tape.recordMix(false);
    s.run(256, {noteOffEvent(0, 57)});
    s.run(200000);
    const auto path = s.tape.chosen();
    const auto before = bytesOf(path);
    REQUIRE(soundFrames(s.tape.edits()) == 48000);
    CHECK_FALSE(s.tape.edited());

    const Sound cut = withoutPart(s.tape.edits(), {12000, 24000});
    s.tape.edit("another.wav", cut);
    CHECK_FALSE(s.tape.edited());
    s.tape.edit(path, cut);
    CHECK(s.tape.edited());
    CHECK(s.tape.length() == doctest::Approx(0.75));
    s.tape.settle();
    s.run(256);
    s.tape.settle();
    s.tape.play();
    const auto played = s.run(48000);
    CHECK_FALSE(s.tape.playing());
    CHECK(s.tape.position() == doctest::Approx(0.75));
    const auto same = [&](std::size_t at, std::size_t from) {
        float off = 0.f;
        for (std::size_t i = 0; i < 2 * 8000; ++i) off = std::max(off, std::fabs(played[2 * at + i] - heard[2 * from + i]));
        return off;
    };
    CHECK(same(2000, 2000) < 1.0e-6f);
    CHECK(same(14000, 26000) < 1.0e-6f);
    CHECK(bytesOf(path) == before);

    // The picture shows the edited sound.
    s.tape.edit(path, withSilence(s.tape.edits(), {18000, 36000}));
    const auto drawn = s.tape.picture(4);
    CHECK(drawn[0] > 0.01f);
    CHECK(drawn[3] == 0.f);

    // Saving makes a new file next to it and goes on with that.
    s.messages();
    s.tape.saveEdits();
    s.tape.settle();
    REQUIRE(s.files(".wav").size() == 2);
    CHECK(s.tape.chosen() != path);
    CHECK(s.tape.chosen().stem().string().ends_with("-mix-edited"));
    CHECK_FALSE(s.tape.edited());
    CHECK(s.messages().find("Saved your edits") != std::string::npos);
    CHECK(readWav(s.tape.chosen()).size() == 2 * 36000);
    CHECK(bytesOf(path) == before);
    s.tape.saveEdits();
    s.tape.settle();
    CHECK(s.files(".wav").size() == 2);  // there was nothing new to save
}

TEST_CASE("a part of a recording plays alone, and Play goes on behind it") {
    Studio s;
    s.run(1000, {noteOnEvent(0, 57, 100)});
    s.tape.recordMix(true);
    s.run(96000);
    s.tape.recordMix(false);
    s.run(256, {noteOffEvent(0, 57)});
    s.run(200000);
    s.tape.settle();
    s.engine->playRecording(0.5, 1.0);
    s.tape.settle();
    s.run(256);
    s.tape.settle();
    CHECK(s.tape.playing());
    s.run(24000);
    CHECK_FALSE(s.tape.playing());
    CHECK(s.tape.position() == doctest::Approx(1.0).epsilon(0.001));
    CHECK(peak(s.run(4800)) < 1.0e-4f);
    s.tape.play();
    s.tape.settle();
    s.run(256);
    s.tape.settle();
    CHECK(s.tape.playing());
    s.run(12000);
    CHECK(s.tape.playing());
    CHECK(s.tape.position() > 1.2);
}

TEST_CASE("edits are never lost: another recording, a new one, and the end of the program save them") {
    TempDir folder("kept");
    const auto edited = [&] {
        int n = 0;
        for (const Recording& r : listRecordings(folder.path(), ".wav")) n += r.name.find("-edited") != std::string::npos ? 1 : 0;
        return n;
    };
    auto e = makeEngine();
    std::filesystem::path first, second;
    {
        Recorder tape;
        tape.setMixFormat({true, false, 16, folder.path().string()});
        e->attach(&tape);
        const auto record = [&] {
            tape.recordMix(true);
            render(*e, 9600);
            tape.recordMix(false);
            render(*e, 256);
            tape.settle();
            return tape.chosen();
        };
        const auto cut = [&] {
            tape.edit(tape.chosen(), withoutPart(tape.edits(), {0, 4800}));
            tape.settle();
        };
        first = record();
        cut();
        second = record();
        CHECK(first != second);
        CHECK(edited() == 1);
        cut();
        tape.choose(first);
        tape.settle();
        CHECK(edited() == 2);
        CHECK_FALSE(tape.edited());  // the original is as it was
        cut();
        tape.prepare(44100.f);  // another sound card
        tape.settle();
        CHECK(tape.edited());
        CHECK(tape.length() == doctest::Approx(0.1));
        CHECK(edited() == 2);
        tape.dropEdits();
        tape.choose(second);
        tape.settle();
        CHECK(edited() == 2);
        cut();
        e->attach(nullptr);
    }
    CHECK(edited() == 3);
    for (const Recording& r : listRecordings(folder.path(), ".wav"))
        CHECK(WavReader::open(r.path)->frames() == (r.name.find("-edited") != std::string::npos ? 4800 : 9600));
}

TEST_CASE("the full mix can be muted without a click, and a recording doesn't notice") {
    Studio s;
    s.engine->tracks().track(0).osc().setParam(Oscillator::PWave, 0.f);
    const auto before = s.run(4800, {noteOnEvent(0, 57, 100)});
    s.tape.recordMix(true);
    s.engine->setMuted(true);
    const auto fading = s.run(4800);
    s.engine->metronome().setOn(true);
    // It fades within some milliseconds, and from then on there is nothing, not even the metronome.
    CHECK(peak(fading) > 0.f);
    CHECK(biggestStep(leftOf(fading)) < 1.5f * biggestStep(leftOf(before)));
    s.engine->takeOutputPeak();
    CHECK(peak(s.run(48000)) == 0.f);
    CHECK(s.engine->takeOutputPeak() == 0.f);
    s.engine->setMuted(false);
    CHECK(peak(s.run(4800)) > 0.01f);
    s.tape.recordMix(false);
    s.run(256);
    REQUIRE(s.files(".wav").size() == 1);
    const std::vector<float> kept = readWav(s.files(".wav")[0].path);
    REQUIRE(kept.size() == 2 * 57600);
    CHECK(peak({kept.begin() + 40000, kept.begin() + 60000}) > 0.01f);

    // No setup opens in silence.
    CHECK(dumpSetup(*s.engine).find("muted") == std::string::npos);
}
