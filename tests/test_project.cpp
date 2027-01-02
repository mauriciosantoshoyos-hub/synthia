// SPDX-License-Identifier: GPL-3.0-or-later
// Projects and exported tracks: what comes back, what stays, and the sound files.
#include "core/files.h"
#include "doctest.h"
#include "gui/prefs.h"
#include "helpers.h"
#include "project/project.h"
#include "tape/midi_file.h"
#include "tape/recorder.h"

#include <cstring>
#include <fstream>
#include <iterator>

using namespace synth;
using namespace test;
namespace fs = std::filesystem;

namespace {

std::vector<uint8_t> bytesOf(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

/// The samples of a 32-bit float WAV file, both sides after each other.
std::vector<float> samplesOf(const fs::path& path) {
    const std::vector<uint8_t> b = bytesOf(path);
    const std::array<uint8_t, 4> mark{'d', 'a', 't', 'a'};
    const auto at = std::search(b.begin(), b.end(), mark.begin(), mark.end());
    REQUIRE(at != b.end());
    std::vector<float> out(static_cast<std::size_t>(b.end() - at - 8) / sizeof(float));
    std::memcpy(out.data(), &*at + 8, out.size() * sizeof(float));
    return out;
}

LoopNote note(int start, int length, int key) {
    LoopNote n{};
    n.start = start;
    n.length = length;
    n.note = static_cast<uint8_t>(key);
    n.velocity = 100;
    return n;
}

void fillLoop(AudioEngine& e, int track, int slot, int key) {
    Looper& loop = e.tracks().track(track).looper();
    loop.select(slot);
    loop.setParam(Looper::PBars, 0.f);
    loop.setNotes({note(0, kLoopTicks / 2, key), note(2 * kLoopTicks, kLoopTicks / 2, key + 3)});
}

/// Two tracks with loops, one with a pattern, one with nothing.
struct Studio {
    explicit Studio(const char* name) : dir(name), presets(SYNTH_PRESET_DIR, dir.path() / "own") {
        presets.clear(*engine);
        engine->tracks().setTrackCount(4);
        REQUIRE(presets.load(*engine, 0, "House Piano") == PresetResult::Ok);
        REQUIRE(presets.load(*engine, 1, "Deep Sub") == PresetResult::Ok);
        for (int v = 0; v < 4; ++v) engine->tracks().track(v).seq().setParam(Sequencer::POn, 0.f);
        for (int v = 0; v < 4; ++v) engine->tracks().track(v).seq().clearSteps();
        fillLoop(*engine, 0, 1, 64);
        fillLoop(*engine, 0, 0, 60);
        fillLoop(*engine, 1, 0, 40);
        engine->tracks().track(2).seq().setStep(0, {true, 72, 100, 0.5f});
        engine->tracks().mixer().setTrackLevelDb(1, -7.f);
        engine->tracks().mixer().setTrackPan(1, 0.5f);
        engine->clock().setBpm(150.f);
    }
    TempDir dir;
    std::unique_ptr<AudioEngine> engine = makeEngine();
    PresetStore presets;
};

BounceReport runToEnd(const ExportPlan& plan) {
    std::atomic<float> progress{0.f};
    const std::atomic<bool> cancel{false};
    const BounceReport r = bounce(plan.setup, plan.takes, plan.sampleRate, plan.passes, plan.files, progress, cancel);
    if (r.result == BounceResult::Ok) CHECK(progress == 1.f);
    return r;
}

int filesIn(const fs::path& folder) {
    int n = 0;
    for (const auto& e : fs::recursive_directory_iterator(folder)) n += e.is_regular_file();
    return n;
}
}  // namespace

TEST_CASE("a project brings everything back, and what was open before can be brought back too") {
    Studio s("project");
    s.engine->song().lane(0).set({{0, 2, 1}, {2, 1, 0}});
    s.engine->tracks().setSelected(1);
    const std::string music = dumpSetup(*s.engine);
    const ExportPlan plan = planProject(*s.engine, s.presets, s.dir.path() / "p", true, 24);
    REQUIRE(writeProject(*s.engine, s.presets, "Night \"drive\"", plan, "{}", {{"My map", "{}"}}));
    CHECK(fs::exists(s.dir.path() / "p" / "tracks" / "1-House-Piano.json"));
    CHECK(fs::exists(s.dir.path() / "p" / "maps" / "My-map.json"));

    s.presets.clear(*s.engine);
    s.engine->clock().setBpm(99.f);
    const std::string other = dumpSetup(*s.engine);
    const auto project = readProject(s.dir.path() / "p");
    REQUIRE(project);
    CHECK(project->name == "Night \"drive\"");
    s.engine->clock().setPlaying(true);
    REQUIRE(openProject(*s.engine, s.presets, *project));
    CHECK(dumpSetup(*s.engine) == music);
    CHECK(s.engine->tracks().selectedIndex() == 1);
    CHECK(s.presets.current(0) == "House Piano");
    CHECK_FALSE(s.engine->clock().playing());
    // Even without a change there is a way back, because a project isn't in the list of setups.
    REQUIRE(s.presets.canRestoreTracks());
    s.presets.restoreTracks(*s.engine);
    CHECK(dumpSetup(*s.engine) == other);
    s.presets.restoreTracks(*s.engine);
    CHECK(dumpSetup(*s.engine) == music);
}

TEST_CASE("what isn't a project changes nothing") {
    Studio s("bad-project");
    const std::string music = dumpSetup(*s.engine);
    for (const char* text : {"", "{", "[]", "{}", R"({"synthia":"track","track":{}})", R"({"synthia":"project"})", R"({"synthia":"project","setup":[]})",
                             R"({"synthia":5,"setup":{}})"})
        CHECK_FALSE(parseProject(text));
    // It looks like a project, but there is no music in it.
    const auto empty = parseProject(R"({"synthia":"project","setup":{"voices":7},"presets":{"../x":{},"a":5},"selected":"x","name":3})");
    REQUIRE(empty);
    CHECK_FALSE(openProject(*s.engine, s.presets, *empty));
    CHECK(dumpSetup(*s.engine) == music);
    CHECK_FALSE(readProject(s.dir.path() / "nowhere"));
    CHECK_FALSE(projectFolder(s.dir.path()));
    CHECK_FALSE(projectFolder(""));
    for (const char* text : {"", "{}", R"({"synthia":"track"})", R"({"synthia":"project","track":{}})"}) CHECK_FALSE(parseTrackFile(text));
    CHECK_FALSE(openTrack(*s.engine, s.presets, {R"({"osc":3})", {}}));
    CHECK(dumpSetup(*s.engine) == music);
}

TEST_CASE("an exported track joins another project with its sound, loops, pattern and place in the song") {
    Studio s("track");
    s.engine->song().lane(0).set({{4, 2, 1}});
    s.engine->tracks().mixer().setTrackLevelDb(0, -3.f);
    const std::string track = dumpWholeTrack(*s.engine, 0, "House Piano");
    const ExportPlan plan = planTrack(*s.engine, s.presets, 0, s.dir.path() / "t", false, 24);
    REQUIRE(writeTrack(*s.engine, s.presets, 0, plan));
    REQUIRE(runToEnd(plan).result == BounceResult::Ok);
    CHECK(fs::exists(s.dir.path() / "t" / "t.mid"));
    CHECK_FALSE(fs::exists(s.dir.path() / "t" / "t.wav"));

    Studio other("track-other");
    other.engine->tracks().setTrackCount(2);
    const std::string first = dumpWholeTrack(*other.engine, 0, "x"), second = dumpWholeTrack(*other.engine, 1, "x");
    const auto file = trackFile(s.dir.path() / "t");
    REQUIRE(file);
    const auto read = parseTrackFile(readTextFile(*file).value_or(""));
    REQUIRE(read);
    REQUIRE(openTrack(*other.engine, other.presets, *read));
    CHECK(other.engine->tracks().trackCount() == 3);
    CHECK(other.engine->tracks().selectedIndex() == 2);
    // Only its color is another one, because a track here has the same.
    CHECK(other.engine->tracks().track(2).label().color == kTrackColors[2]);
    other.engine->tracks().track(2).label().color = kTrackColors[0];
    CHECK(dumpWholeTrack(*other.engine, 2, "House Piano") == track);
    CHECK(other.presets.current(2) == "House Piano");
    CHECK(dumpWholeTrack(*other.engine, 0, "x") == first);
    CHECK(dumpWholeTrack(*other.engine, 1, "x") == second);
    for (int n = 4; n <= kMaxTracks; ++n) CHECK(openTrack(*other.engine, other.presets, *read));
    CHECK_FALSE(openTrack(*other.engine, other.presets, *read));
    CHECK(other.engine->tracks().trackCount() == kMaxTracks);
}

TEST_CASE("the user's own presets travel with a project, and never overwrite others") {
    Studio s("own-presets");
    s.engine->tracks().track(0).osc().setParam(0, 1.f);
    REQUIRE(s.presets.save(*s.engine, 0, "Mine", false, 0) == PresetResult::Ok);
    const Project p = currentProject(*s.engine, s.presets, "x");
    REQUIRE(p.presets.size() == 1);
    const auto same = parseProject(dumpProject(p));
    REQUIRE(same);

    Studio other("own-presets-2");
    REQUIRE(openProject(*other.engine, other.presets, *same));
    CHECK(other.presets.isOwn(PresetKind::Sound, "Mine"));
    CHECK_FALSE(other.presets.edited(*other.engine, 0));

    other.presets.load(*other.engine, 0, "Init");
    REQUIRE(other.presets.save(*other.engine, 0, "Mine", true, 0) == PresetResult::Ok);
    const auto before = other.presets.ownText("Mine");
    REQUIRE(openProject(*other.engine, other.presets, *same));
    CHECK(other.presets.ownText("Mine") == before);
    CHECK(dumpWholeTrack(*other.engine, 0, "Mine") == dumpWholeTrack(*s.engine, 0, "Mine"));
}

TEST_CASE("a project changes how to record and which maps to use, but nothing about the computer") {
    UiPrefs mine, theirs;
    mine.audioDevice = "Mine";
    mine.controllerMaps = {{"Pads", "A"}, {"Keys", "B"}};
    mine.trackRecording[0].file.folder = "/mine";
    theirs.audioDevice = "Theirs";
    theirs.sampleRate = 44100;
    theirs.fontSize = 30;
    theirs.dark = false;
    theirs.windowWidth = 700;
    theirs.exportFolder = "/theirs";
    theirs.controllerMaps = {{"Pads", "C"}};
    theirs.mixRecording.bits = 32;
    theirs.mixRecording.folder = "/theirs";
    theirs.trackRecording[0].file.folder = "/theirs";
    theirs.trackRecording[0].file.midi = true;
    theirs.trackRecording[0].file.bits = 16;
    const UiPrefs got = withProjectSettings(mine, theirs);
    UiPrefs expected = mine;
    expected.controllerMaps = {{"Pads", "C"}, {"Keys", "B"}};
    expected.mixRecording.bits = 32;
    expected.trackRecording[0] = theirs.trackRecording[0];
    expected.trackRecording[0].file.folder = "/mine";
    CHECK(got == expected);
    UiPrefs exporting;
    exporting.exportSound = false;
    exporting.exportBits = 16;
    exporting.exportFolder = "~/a \"b\"";
    CHECK(parseUiPrefs(dumpUiPrefs(exporting)) == exporting);
}

TEST_CASE("without a song, one round of what is switched on is written, and the rest gets a run of its own") {
    Studio s("rounds");
    s.engine->tracks().track(0).looper().setParam(Looper::POn, 1.f);
    TrackSet all{true, true, true, true};
    const auto passes = bouncePasses(*s.engine, all, true);
    REQUIRE(passes.size() == 2);
    CHECK((passes[0].mix && passes[0].tracks[0] && !passes[0].tracks[1]));
    CHECK((!passes[1].mix && passes[1].loops[1] && passes[1].patterns[2] && !passes[1].tracks[3]));
    // With nothing on, everything plays.
    s.engine->tracks().track(0).looper().setParam(Looper::POn, 0.f);
    const auto together = bouncePasses(*s.engine, all, true);
    REQUIRE(together.size() == 1);
    CHECK((together[0].tracks[0] && together[0].tracks[1] && together[0].tracks[2] && !together[0].tracks[3]));

    const ExportPlan plan = planProject(*s.engine, s.presets, s.dir.path() / "r", true, 32);
    REQUIRE(runToEnd(plan).result == BounceResult::Ok);
    CHECK(filesIn(s.dir.path() / "r") == 7);  // three times two, and the mix
    const auto piano = samplesOf(fs::path(plan.files.tracks[0]).concat(".wav")), mix = samplesOf(s.dir.path() / "r" / "mix.wav");
    CHECK(piano.size() == mix.size());
    CHECK(piano.size() >= 2 * static_cast<std::size_t>(1.6f * kRate));  // a bar at 150 BPM, and what rings on
    CHECK(rms(piano) > 0.005f);
    CHECK(rms(mix) > 0.005f);
    CHECK(peak(mix, mix.size() - 1000) < 1.0e-3f);

    const auto midi = bytesOf(fs::path(plan.files.tracks[0]).concat(".mid"));
    const auto notes = readMidiNotes(midi);
    REQUIRE(notes);
    REQUIRE(notes->notes.size() == 2);
    const FittedLoop fitted = fitLoop(*notes);
    CHECK(fitted.bars == 0);
    CHECK(fitted.notes[0].note == 60);
    CHECK(fitted.notes[0].start == 0);
    CHECK(std::abs(fitted.notes[1].start - 2 * kLoopTicks) <= 1);
}

TEST_CASE("a song is written from its first bar to its last, with all files in line") {
    Studio s("song");
    s.engine->song().lane(0).set({{1, 1, 0}});
    s.engine->song().lane(1).set({{0, 3, 0}});
    s.engine->song().setRepeats(true);  // or it would never end
    const ExportPlan plan = planProject(*s.engine, s.presets, s.dir.path() / "s", true, 32);
    REQUIRE(plan.passes.size() == 2);  // the pattern of track 3 isn't in the song
    CHECK((plan.passes[0].song && plan.passes[0].bars == 3 && plan.passes[0].mix));
    REQUIRE(runToEnd(plan).result == BounceResult::Ok);
    const auto piano = samplesOf(fs::path(plan.files.tracks[0]).concat(".wav")), bass = samplesOf(fs::path(plan.files.tracks[1]).concat(".wav"));
    REQUIRE(piano.size() == bass.size());
    const std::size_t bar = 2 * static_cast<std::size_t>(1.6f * kRate);
    CHECK(peak({piano.begin(), piano.begin() + static_cast<long>(bar) - 200}) < 1.0e-4f);
    CHECK(peak({piano.begin() + static_cast<long>(bar), piano.begin() + static_cast<long>(bar) + 20000}) > 0.01f);
    CHECK(peak({bass.begin(), bass.begin() + 20000}) > 0.01f);
    const auto midi = bytesOf(fs::path(plan.files.tracks[1]).concat(".mid"));
    const auto notes = readMidiNotes(midi);
    REQUIRE(notes);
    CHECK(notes->notes.size() == 6);
    // What the user hears and has set wasn't touched.
    CHECK(s.engine->song().repeats());
}

TEST_CASE("the mix in a project is what the engine plays") {
    Studio s("same");
    s.engine->tracks().track(0).looper().setParam(Looper::POn, 1.f);
    s.engine->tracks().track(1).looper().setParam(Looper::POn, 1.f);
    const ExportPlan plan = planProject(*s.engine, s.presets, s.dir.path() / "m", true, 32);
    REQUIRE(runToEnd(plan).result == BounceResult::Ok);
    const auto file = samplesOf(s.dir.path() / "m" / "mix.wav");
    const auto live = makeEngine();
    REQUIRE(applySetup(*live, plan.setup));
    render(*live, 40 * 256);
    live->clock().playFrom(0.0);
    const auto heard = render(*live, 2 * 256 * 100);
    REQUIRE(file.size() > heard.size());
    float most = 0.f;
    for (std::size_t i = 0; i < heard.size(); ++i) most = std::max(most, std::fabs(heard[i] - file[i]));
    CHECK(most < 1.0e-4f);
}

TEST_CASE("sound files can be stopped, and leave nothing half done") {
    Studio s("stop");
    s.engine->song().lane(0).set({{0, 200, 0}});
    const ExportPlan plan = planProject(*s.engine, s.presets, s.dir.path() / "x", true, 16);
    {
        ExportJob job(plan);
        while (job.progress() < 0.01f && !job.result()) std::this_thread::yield();
        render(*s.engine, 4800);  // playing goes on meanwhile
        job.cancel();
        while (!job.result()) std::this_thread::yield();
        CHECK(job.result()->result == BounceResult::Cancelled);
    }
    CHECK(filesIn(s.dir.path() / "x") == 0);
    { const ExportJob job(plan); }  // as when the program is closed
    CHECK(filesIn(s.dir.path() / "x") == 0);
    // A folder that can't be made.
    std::ofstream(s.dir.path() / "file") << "x";
    CHECK(runToEnd(planProject(*s.engine, s.presets, s.dir.path() / "file" / "y", true, 16)).result == BounceResult::WriteFailed);
    CHECK_FALSE(writeProject(*s.engine, s.presets, "n", planProject(*s.engine, s.presets, s.dir.path() / "file" / "y", true, 16), "{}", {}));
}

TEST_CASE("exports get a folder of their own, and the newest comes first in the list") {
    const TempDir dir("folders");
    const fs::path a = newExportFolder(dir.path(), 1'000'000'000, "My song/1");
    CHECK(a.parent_path() == dir.path());
    CHECK(a.filename().string().ends_with("-My-song-1"));
    fs::create_directories(a);
    const fs::path b = newExportFolder(dir.path(), 1'000'000'000, "My song/1");
    CHECK(b.filename() == a.filename().string() + "-2");
    const fs::path c = newExportFolder(dir.path(), 1'100'000'000, "");
    fs::create_directories(dir.path() / "something else");
    for (const fs::path& f : {a, b, c}) REQUIRE(writeTextFile(f / "project.json", "{}"));
    const auto list = listProjects(dir.path());
    REQUIRE(list.size() == 3);
    CHECK(list[0].path == c);
    CHECK(list[1].path == b);
    CHECK(projectFolder(a / "project.json") == a);
    CHECK(listProjects(dir.path() / "nowhere").empty());
    CHECK(listTracks(dir.path()).empty());
}

TEST_CASE("a track that is too loud for its file is reported, and a float file holds it") {
    Studio s("loud");
    s.engine->tracks().track(1).amp().setParam(0, 24.f);
    s.engine->tracks().track(1).looper().setParam(Looper::POn, 1.f);
    for (const int bits : {16, 24, 32}) {
        const ExportPlan plan = planTrack(*s.engine, s.presets, 1, s.dir.path() / std::to_string(bits), true, bits);
        const BounceReport r = runToEnd(plan);
        REQUIRE(r.result == BounceResult::Ok);
        CHECK(r.clipped[1] == (bits < 32));
        CHECK_FALSE(r.clipped[0]);
        if (bits == 32) CHECK(peak(samplesOf(fs::path(plan.files.tracks[1]).concat(".wav"))) > 1.f);
    }
}

TEST_CASE("exported files and the tracks in them have the names that the user gave the tracks") {
    Studio s("named");
    s.engine->tracks().track(0).label() = {"Verse / bass", "first try"};
    const ExportPlan plan = planProject(*s.engine, s.presets, s.dir.path() / "p", true, 24);
    CHECK(plan.files.tracks[0].filename() == "1-Verse-bass");
    REQUIRE(writeProject(*s.engine, s.presets, "P", plan, "{}", {}));
    const auto project = readProject(s.dir.path() / "p");
    REQUIRE(project);
    s.presets.clear(*s.engine);
    REQUIRE(openProject(*s.engine, s.presets, *project));
    CHECK(s.engine->tracks().track(0).label().name == "Verse / bass");
    CHECK(s.engine->tracks().track(0).label().remark == "first try");
    CHECK(s.presets.current(0) == "House Piano");
}

TEST_CASE("with ten tracks and more, the files of a project have numbers of two digits") {
    Studio s("numbers");
    const auto names = [&] {
        std::vector<std::string> out;
        const ExportPlan plan = planProject(*s.engine, s.presets, s.dir.path() / "p", false, 24);
        for (const int v : {0, 9}) out.push_back(plan.files.tracks[static_cast<std::size_t>(v)].filename().string().substr(0, 3));
        return out;
    };
    CHECK(names()[0] == "1-H");
    s.engine->tracks().setTrackCount(10);
    CHECK(names()[0] == "01-");
    CHECK(names()[1] == "10-");
}
