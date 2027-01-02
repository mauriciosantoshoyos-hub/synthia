// SPDX-License-Identifier: GPL-3.0-or-later
// The whole panel, drawn without a window and used with a pretend mouse.
#include "doctest.h"
#include "gui/app.h"
#include "gui/help_text.h"
#include "gui/layout.h"
#include "gui/theme.h"
#include "mic/take_file.h"
#include "core/files.h"
#include "project/project.h"
#include "tape/recorder.h"
#include "helpers.h"
#include "imgui_internal.h"

#include <chrono>
#include <set>
#include <thread>

using namespace synth;
using namespace test;

namespace {
/// A panel that nobody sees. Each frame is laid out in full, but not painted.
struct Panel {
    explicit Panel(float width = 1300, float height = 1900) {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(width, height);
        io.Fonts->AddFontDefault();
        unsigned char* pixels = nullptr;
        int w = 0, h = 0;
        io.Fonts->GetTexDataAsAlpha8(&pixels, &w, &h);
        fonts = {io.Fonts->Fonts[0], io.Fonts->Fonts[0], 13.f};
        applyStyle(theme, fonts.px);
        presets.clear(*engine);
        test::setVariable("XDG_MUSIC_DIR", user.path());  // clicks on Record must not write into a real home
        engine->attach(&recorder);
    }
    ~Panel() {
        engine->attach(nullptr);
        ImGui::DestroyContext();
    }
    Panel(const Panel&) = delete;
    Panel& operator=(const Panel&) = delete;

    void frame() {
        ImGui::GetIO().DeltaTime = 1.f / 60.f;
        ImGui::NewFrame();
        drawPanel(state, *engine, presets, controllers, host, theme, fonts);
        ImGui::Render();
    }
    /// Point somewhere and return the control there, or 0.
    ImGuiID point(float x, float y) {
        ImGui::GetIO().AddMousePosEvent(x, y);
        frame();
        return GImGui->HoveredId;
    }
    /// Report whether another control has the same ID as the one under the mouse.
    bool clash() {
        frame();
        return GImGui->HoveredIdPreviousFrameItemCount > 1;
    }
    void click() {
        for (const bool down : {true, false}) {
            ImGui::GetIO().AddMouseButtonEvent(0, down);
            frame();
        }
        frame();
    }
    void closePopups() {
        ImGui::ClosePopupToLevel(0, false);
        frame();
        frame();
    }

    TempDir user{"panel"};
    std::unique_ptr<AudioEngine> engine = makeEngine();
    PresetStore presets{SYNTH_PRESET_DIR, user.path()};
    Controllers controllers{*engine, std::filesystem::path(SYNTH_PRESET_DIR).parent_path() / "maps", user.path() / "maps"};
    Recorder recorder;
    PanelState state;
    HostInfo host;
    Theme theme = makeTheme(true);
    Fonts fonts;
};

struct Spot {
    ImGuiID id;
    float x, y;
};

/// Move the mouse over an area and list every control in it. Fails for each one that shares its ID.
std::vector<Spot> sweep(Panel& p, const ImRect& area, float coarseness = kSlowBuild ? 2.2f : 1.f) {
    std::vector<Spot> found;
    std::set<ImGuiID> seen;
    for (float y = area.Min.y + 4; y < area.Max.y; y += 17 * coarseness)
        for (float x = area.Min.x + 4; x < area.Max.x; x += 20 * coarseness) {
            const ImGuiID id = p.point(x, y);
            if (!id || !seen.insert(id).second) continue;
            found.push_back({id, x, y});
            CAPTURE(x);
            CAPTURE(y);
            CHECK_FALSE(p.clash());
        }
    return found;
}
}  // namespace

TEST_CASE("no two controls of the panel share an ID, not even in its menus") {
    Panel p;
    // Every click below may change what is on the panel, so each one starts from the same picture.
    const auto restart = [&] {
        p.presets.clear(*p.engine);
        p.engine->tracks().setTrackCount(3);
        p.engine->tracks().setSelected(0);
        p.engine->tracks().track(0).notes().setParam(NoteSettings::PNotes, 3.f);
        p.state.mapping = p.state.help = false;
        p.state.prefs = UiPrefs{};
        p.frame();
    };
    restart();
    const std::vector<Spot> controls = sweep(p, ImRect(0, 0, 1300, 1900));
    CHECK(controls.size() > (kSlowBuild ? 60 : 150));
    int menus = 0;
    for (const Spot& c : controls) {
        restart();
        if (p.point(c.x, c.y) != c.id) continue;  // a loaded preset or a longer pattern moved it
        p.click();
        if (GImGui->OpenPopupStack.Size == 0) continue;
        ++menus;
        if (const ImGuiWindow* w = GImGui->OpenPopupStack.back().Window) sweep(p, w->Rect());
        p.closePopups();
    }
    CHECK(menus >= (kSlowBuild ? 3 : 8));
}

TEST_CASE("Escape closes a menu first, and only then stops everything") {
    Panel p(1300, 900);
    const auto escape = [&] {
        for (const bool down : {true, false}) {
            ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, down);
            p.frame();
        }
    };
    p.frame();
    for (const Spot& c : sweep(p, ImRect(0, 0, 1300, 30), 1.f)) {
        p.point(c.x, c.y);
        p.click();
        if (GImGui->OpenPopupStack.Size > 0) break;
    }
    REQUIRE(GImGui->OpenPopupStack.Size > 0);
    for (int i = 0; i < 5; ++i) p.frame();  // nobody is faster than that
    p.engine->clock().setPlaying(true);
    escape();
    CHECK(GImGui->OpenPopupStack.Size == 0);
    CHECK(p.engine->clock().playing());
    escape();
    CHECK_FALSE(p.engine->clock().playing());
}

TEST_CASE("the sequencer's Play button switches it on and starts at step 1, and Stop stops it") {
    Panel p(1300, 900);
    p.state.prefs.showSong = false;
    p.frame();
    Sequencer& seq = p.engine->tracks().track(0).seq();
    render(*p.engine, 40000);  // the transport runs from the start, so it is somewhere in the middle by now
    const auto press = [&] {
        for (const Spot& c : sweep(p, ImRect(300, 60, 1300, 260), 1.f)) {
            const bool playing = p.engine->playingSequencer(0);
            p.point(c.x, c.y);
            if (std::string(GImGui->HoveredWindow ? GImGui->HoveredWindow->Name : "").find("seq") == std::string::npos) continue;
            if (c.id != GImGui->HoveredWindow->GetID(playing ? "■ Stop##play" : "▶ Play##play")) continue;
            p.click();
            return true;
        }
        return false;
    };
    REQUIRE(press());
    CHECK(seq.on());
    CHECK(p.engine->clock().playing());
    render(*p.engine, 256);
    CHECK(seq.position() == 0);
    // Stopping it leaves the loops alone, and stops the transport only when nothing else needs it.
    p.engine->tracks().track(0).looper().setParam(Looper::POn, 1.f);
    REQUIRE(press());
    CHECK(seq.on());  // the Play at the top would play it again
    CHECK_FALSE(p.engine->playingSequencer(0));
    CHECK(p.engine->clock().playing());
    p.engine->tracks().track(0).looper().setParam(Looper::POn, 0.f);
    REQUIRE(press());
    REQUIRE(press());
    CHECK_FALSE(p.engine->clock().playing());
}

TEST_CASE("rows of notes: a click fills them, and rows that the track can't play don't react") {
    Panel p(1300, 1200);
    p.state.prefs.showSong = false;
    Track& v = p.engine->tracks().track(0);
    v.notes().setParam(NoteSettings::PNotes, 2.f);
    for (int row = 0; row < 4; ++row) v.seq().setStep(0, {true, static_cast<uint8_t>(60 + row), 100, 0.5f}, row);
    p.frame();
    const auto pattern = v.seq().steps();
    int changed = 0;
    for (const Spot& c : sweep(p, ImRect(400, 60, 1300, 420), 1.f)) {
        // A click on Rec or on the length would change what the next ones do.
        v.seq().setRecording(false);
        v.seq().setParam(Sequencer::PLength, 16.f);
        p.frame();
        p.point(c.x, c.y);
        if (!GImGui->HoveredWindow || std::string(GImGui->HoveredWindow->Name).find("seq") == std::string::npos) continue;
        const SeqStep second = v.seq().step(4, 1);
        p.click();
        if (GImGui->OpenPopupStack.Size > 0) p.closePopups();
        changed += v.seq().step(4, 1) != second;
        v.notes().setParam(NoteSettings::PNotes, 2.f);
        if (v.seq().empty()) v.seq().setSteps(pattern);  // that was Clear, which takes them all
        CHECK(v.seq().step(0, 2) == SeqStep{true, 62, 100, 0.5f});
        CHECK(v.seq().step(0, 3) == SeqStep{true, 63, 100, 0.5f});
    }
    CHECK(changed == 1);
}

TEST_CASE("Clear empties the pattern, and can be undone until there is a new one") {
    Panel p(1300, 900);
    Sequencer& seq = p.engine->tracks().track(0).seq();
    for (int row = 0; row < 3; ++row) seq.setStep(4, {true, static_cast<uint8_t>(60 + row), 90, 0.5f}, row);
    const auto before = seq.steps();
    p.frame();
    // The button is the one thing in the card that empties everything at once.
    ImVec2 at(-1, -1);
    for (const Spot& c : sweep(p, ImRect(300, 60, 1300, 420), 1.f)) {
        seq.setSteps(before);
        seq.setRecording(false);
        seq.setParam(Sequencer::PLength, 16.f);
        p.state.clearedSteps = {};
        p.frame();
        p.point(c.x, c.y);
        if (!GImGui->HoveredWindow || std::string(GImGui->HoveredWindow->Name).find("seq") == std::string::npos) continue;
        p.click();
        if (GImGui->OpenPopupStack.Size > 0) p.closePopups();
        if (seq.empty()) at = ImVec2(c.x, c.y);
    }
    REQUIRE(at.x > 0);
    seq.setSteps(before);
    seq.setRecording(false);
    seq.setParam(Sequencer::PLength, 16.f);
    p.state.clearedSteps = {};
    p.frame();
    p.point(at.x, at.y);
    p.click();
    REQUIRE(seq.empty());
    p.frame();
    p.click();
    CHECK(seq.steps() == before);
    p.frame();
    p.click();
    CHECK(seq.empty());
    seq.toggleStep(0, 0);  // a new pattern: the old one is gone for good
    p.frame();
    CHECK(p.state.clearedSteps[0].empty());
}

TEST_CASE("the help scrolls to the part that was clicked in its picture") {
    Panel p(1300, 700);
    const auto scrolled = [] {
        float most = 0.f;
        for (const ImGuiWindow* w : GImGui->Windows)
            if (w->WasActive) most = std::max(most, w->Scroll.y);
        return most;
    };
    p.state.help = true;
    p.frame();
    REQUIRE(scrolled() == 0.f);
    float before = 0.f;
    for (const char* part : {"chain", "song"}) {  // each further down than the last
        p.state.helpReveal = part;
        for (int i = 0; i < 3; ++i) p.frame();
        CAPTURE(part);
        CHECK(scrolled() > before);
        before = scrolled();
    }
    p.state.helpReveal = "loop.picture";
    for (int i = 0; i < 3; ++i) p.frame();
    CHECK(scrolled() < before);
}

TEST_CASE("the song is made with the mouse: place, move, stretch, copy and delete") {
    Panel p(1300, 1000);
    p.engine->tracks().setTrackCount(2);
    p.engine->tracks().track(0).looper().setNotes({{0, 100, 60, 100}});
    p.state.prefs.showNotes = p.state.prefs.showSound = p.state.prefs.showEffects = false;  // the song is below them
    p.frame();
    Song& song = p.engine->song();
    // Find where bar 1 of the first lane is.
    const auto lanesAt = [&]() -> ImVec2 {
        for (ImGuiWindow* w : GImGui->Windows)
            if (w->WasActive && std::string(w->Name).find("timeline") != std::string::npos) return w->Pos;
        return ImVec2(-1, -1);
    };
    p.frame();
    const ImVec2 o = lanesAt();
    REQUIRE(o.x > 0);
    const auto place = [&](float bar, int lane) { return ImVec2(o.x + (0.65f + bar * p.state.songBarW) * 13.f, o.y + (1.7f + 2.3f * static_cast<float>(lane) + 1.f) * 13.f); };
    const auto drag = [&](ImVec2 from, ImVec2 to) {
        p.point(from.x, from.y);
        ImGui::GetIO().AddMouseButtonEvent(0, true);
        p.frame();
        for (int i = 1; i <= 4; ++i) p.point(from.x + (to.x - from.x) * static_cast<float>(i) / 4.f, to.y);
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        p.frame();
        p.frame();
    };
    const auto click = [&](ImVec2 at) {
        p.point(at.x, at.y);
        p.click();
    };
    click(place(2.5f, 0));
    CHECK(song.on());
    CHECK(song.lane(0).blocks() == SongBlocks{{2, 2, 0}});  // two bars long, like the loop
    click(place(5.5f, 1));
    CHECK(song.lane(1).blocks() == SongBlocks{{5, 2, 0}});
    CHECK(p.engine->tracks().selectedIndex() == 1);
    drag(place(2.3f, 0), place(6.3f, 0));
    CHECK(song.lane(0).blocks() == SongBlocks{{6, 2, 0}});
    drag(place(7.95f, 0), place(11.f, 0));
    CHECK(song.lane(0).blocks() == SongBlocks{{6, 5, 0}});
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
    p.frame();
    drag(place(6.5f, 0), place(0.5f, 0));
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
    p.frame();
    CHECK(song.lane(0).blocks() == SongBlocks{{0, 5, 0}, {6, 5, 0}});
    drag(place(0.5f, 0), place(3.5f, 0));  // on top of the other one: it goes back
    CHECK(song.lane(0).blocks() == SongBlocks{{0, 5, 0}, {6, 5, 0}});
    click(place(1.5f, 0));
    CHECK(song.lane(0).blocks().size() == 2);  // a click only selects
    p.point(place(1.5f, 0).x, place(1.5f, 0).y);
    for (const bool down : {true, false}) {
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Delete, down);
        p.frame();
    }
    CHECK(song.lane(0).blocks() == SongBlocks{{6, 5, 0}});
    // The ruler moves the start.
    click(ImVec2(place(6.5f, 0).x, o.y + 8.f));
    CHECK(song.startBar() == 6);
    // A track without a loop but with a pattern puts its sequencer there.
    p.engine->tracks().track(1).seq().setStep(0, {true, 60, 100, 0.5f});
    click(place(10.5f, 1));
    CHECK(blockAt(song.lane(1).blocks(), 10) == SongBlock{10, 1, kSongSequencer});
}

TEST_CASE("the song's marker, fades and keyframes are moved with the mouse") {
    Panel p(1300, 1000);
    p.engine->clock().setPlaying(false);
    p.engine->tracks().setTrackCount(2);
    p.state.prefs.showNotes = p.state.prefs.showSound = p.state.prefs.showEffects = false;
    Song& song = p.engine->song();
    song.lane(0).set({{2, 4, 0}});
    song.setOn(true);
    std::vector<float> out(512);
    const auto run = [&](int frames) {  // the panel and the sound take turns
        for (int i = 0; i < frames; ++i) {
            p.engine->process(out.data(), 256, nullptr, 0);
            p.frame();
        }
    };
    run(3);
    ImVec2 o(-1, -1);
    for (ImGuiWindow* w : GImGui->Windows)
        if (w->WasActive && std::string(w->Name).find("timeline") != std::string::npos) o = w->Pos;
    REQUIRE(o.x > 0);
    const auto x = [&](float bar) { return o.x + (0.65f + bar * p.state.songBarW) * 13.f; };
    const auto drag = [&](ImVec2 from, ImVec2 to) {
        p.point(from.x, from.y);
        p.frame();
        ImGui::GetIO().AddMouseButtonEvent(0, true);
        p.frame();
        for (int i = 1; i <= 4; ++i) p.point(from.x + (to.x - from.x) * static_cast<float>(i) / 4.f, from.y + (to.y - from.y) * static_cast<float>(i) / 4.f);
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        p.frame();
        p.frame();
    };
    const auto key = [&](ImGuiKey k) {
        for (const bool down : {true, false}) {
            ImGui::GetIO().AddKeyEvent(k, down);
            p.frame();
        }
    };
    // The marker: click the ruler, take it by its head, and use the arrow keys.
    const float ruler = o.y + 8.f;
    p.point(x(3.1f), ruler);
    p.click();
    CHECK(song.start() == 12.0);
    CHECK(p.state.markerChosen);
    drag(ImVec2(x(3.f) + 2.f, ruler), ImVec2(x(5.f) + 2.f, ruler));
    CHECK(song.start() == 20.0);
    key(ImGuiKey_LeftArrow);
    CHECK(song.start() == 19.0);
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, true);
    key(ImGuiKey_RightArrow);
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, false);
    CHECK(song.start() == 20.0);
    key(ImGuiKey_Home);
    CHECK(song.start() == 0.0);
    p.point(x(9.f), o.y + 60.f);
    p.frame();
    CHECK(song.lane(0).blocks().size() == 1);

    // The dots of a block make its fades.
    const float top = o.y + 1.7f * 13.f + 5.f;
    p.point(x(4.f), top + 8.f);
    drag(ImVec2(x(2.f) + 0.55f * 13.f, top), ImVec2(x(3.f), top + 20.f));
    CHECK(song.lane(0).blocks()[0].shape.fadeIn == 16);
    p.point(x(4.f), top + 8.f);
    drag(ImVec2(x(6.f) - 1.2f * 13.f, top), ImVec2(x(5.f), top));
    CHECK(song.lane(0).blocks()[0].shape.fadeOut == 16);
    CHECK(song.lane(0).blocks()[0].start == 2);
    drag(ImVec2(x(5.f), top), ImVec2(x(0.f), top));  // as far as the other one
    CHECK(song.lane(0).blocks()[0].shape.fadeOut == 48);
    CHECK_FALSE(p.state.markerChosen);

    // Faders: a click makes a keyframe, a drag moves it, and a right-click takes it away.
    p.state.songFaders = true;
    run(3);
    const auto lane = [&](int row, float up) { return o.y + (1.7f + 3.6f * static_cast<float>(row) + 3.4f * (1.f - up)) * 13.f; };
    p.point(x(4.f), lane(0, 0.5f));
    p.click();
    REQUIRE(song.fader(0).keys().size() == 1);
    CHECK(song.fader(0).keys()[0].at == 64);
    const float db = song.fader(0).keys()[0].db;
    CHECK(db > -30.f);
    CHECK(db < -5.f);
    drag(ImVec2(x(4.f), lane(0, 0.5f)), ImVec2(x(8.f), lane(0, 0.95f)));
    REQUIRE(song.fader(0).keys().size() == 1);
    CHECK(song.fader(0).keys()[0].at == 128);
    CHECK(song.fader(0).keys()[0].db > 0.f);
    p.point(x(2.f), lane(2, 0.3f));  // the full mix is below the last track
    p.click();
    CHECK(song.fader(kMasterFader).keys().size() == 1);
    CHECK(song.fader(1).empty());
    p.point(x(2.f), lane(2, 0.3f));
    p.frame();
    for (const bool down : {true, false}) {
        ImGui::GetIO().AddMouseButtonEvent(1, down);
        p.frame();
    }
    CHECK(song.fader(kMasterFader).empty());
}

TEST_CASE("fader moves become keyframes: with the song standing still, and while it plays") {
    Panel p(1300, 900);
    p.engine->clock().setPlaying(false);
    p.engine->clock().setBpm(240.f);
    p.engine->tracks().setTrackCount(2);
    Song& song = p.engine->song();
    FinalMixer& mix = p.engine->tracks().mixer();
    song.lane(0).set({{0, 8, 0}});
    song.setOn(true);
    std::vector<float> out(512);
    const auto run = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            p.engine->process(out.data(), 256, nullptr, 0);
            p.frame();
        }
    };
    run(4);
    mix.setTrackLevelDb(0, -5.f);
    run(4);
    CHECK(song.fader(0).empty());  // not while this is off
    song.setRecordsFaders(true);
    run(4);
    CHECK(song.fader(0).empty());
    mix.setTrackLevelDb(0, -8.f);
    run(2);
    CHECK(song.fader(0).keys() == FaderKeys{{0, -8.f}});
    p.engine->seekSong(8.0);
    run(4);
    CHECK(song.fader(0).keys().size() == 1);  // going somewhere isn't a move
    mix.setTrackLevelDb(0, 0.f);
    run(2);
    CHECK(song.fader(0).keys() == FaderKeys{{0, -8.f}, {32, 0.f}});
    // Adding and removing tracks moves levels too, and is none either.
    p.presets.addTrack(*p.engine, false);
    run(3);
    p.presets.removeTrack(*p.engine, 1);
    run(3);
    CHECK(song.fader(1).empty());
    CHECK(song.fader(0).keys().size() == 2);

    p.engine->seekSong(0.0);
    p.engine->playSong(true);
    run(200);
    for (int i = 0; i < 150; ++i) {
        mix.setTrackLevelDb(1, -0.1f * static_cast<float>(i));
        run(1);
    }
    run(300);
    p.engine->stopSong();
    run(4);
    const FaderKeys keys = song.fader(1).keys();
    REQUIRE(keys.size() >= 2);
    CHECK(keys.size() < 8);
    CHECK(keys.front().db == doctest::Approx(0.f));
    CHECK(keys.back().db == doctest::Approx(-14.9f).epsilon(0.05));
    CHECK(song.fader(0).keys().size() == 2);
    // The diamond in the mixer makes one where the marker is, and takes it away again.
    song.setRecordsFaders(false);
    p.engine->seekSong(12.0);
    run(3);
    p.state.prefs.showSong = false;
    bool found = false;
    for (float y = 700; y < 900 && !found; y += 6)
        for (float x = 20; x < 130 && !found; x += 6) {
            const std::size_t before = song.fader(0).keys().size();
            p.point(x, y);
            if (!GImGui->HoveredId || !GImGui->HoveredWindow) continue;
            p.click();
            found = song.fader(0).keys().size() == before + 1;
            if (found) CHECK(hasKey(song.fader(0).keys(), 48));
            if (found) p.click();
            if (found) CHECK_FALSE(hasKey(song.fader(0).keys(), 48));
        }
    CHECK(found);
}

TEST_CASE("sixteen tracks fit on the panel, folded or not, in wide and narrow windows") {
    for (const ImVec2 size : {ImVec2(1900, 1100), ImVec2(1300, 900), ImVec2(900, 700), ImVec2(500, 800)}) {
        CAPTURE(size.x);
        Panel p(size.x, size.y);
        p.engine->tracks().setTrackCount(kMaxTracks);
        p.state.prefs.showNotes = p.state.prefs.showSound = p.state.prefs.showEffects = p.state.prefs.showSong = false;
        for (const bool fold : {false, true}) {
            p.state.prefs.foldTracks = fold;
            for (const int track : {0, 9, 15}) {
                p.engine->tracks().setSelected(track);
                for (int i = 0; i < 4; ++i) p.frame();
            }
            // The mixer leaves room for the rest of the panel.
            float page = 0.f;
            for (const ImGuiWindow* w : GImGui->Windows)
                if (w->WasActive && std::string(w->Name).starts_with("Synthia/page_") && std::string(w->Name).find('/', 9) == std::string::npos) page = w->Size.y;
            CHECK(page > 0.3f * size.y);
            CHECK(sweep(p, ImRect(0, size.y - 220.f, size.x, size.y), 1.4f).size() > 8);
        }
        p.state.prefs.showTracks = false;
        p.state.prefs.showSong = p.state.prefs.showVisualizer = true;
        for (const bool faders : {false, true}) {
            p.state.songFaders = faders;
            for (int i = 0; i < 3; ++i) p.frame();
            sweep(p, ImRect(0, 60, size.x, size.y - 200.f), 1.6f);
        }
    }
}

TEST_CASE("a loop recorded in the song appears on its lane") {
    Panel p(1300, 1000);
    p.engine->clock().setPlaying(false);
    p.engine->clock().setBpm(240.f);
    Looper& loop = p.engine->tracks().track(0).looper();
    p.engine->tracks().track(1).looper().setNotes({{0, 100, 60, 100}});
    p.engine->tracks().setTrackCount(2);
    p.engine->song().lane(1).set({{0, 20, 0}});
    p.engine->song().setOn(true);
    p.engine->record(0, true);
    p.frame();
    render(*p.engine, 256);
    render(*p.engine, 5 * 48000);
    p.frame();
    CHECK(p.engine->song().lane(0).blocks().empty());
    render(*p.engine, 4800, {noteOnEvent(0, 60, 100)});
    render(*p.engine, 4800, {noteOffEvent(0, 60)});
    REQUIRE(loop.size() == 1);
    p.frame();
    CHECK(p.engine->song().lane(0).blocks() == SongBlocks{{4, 2, 0}});
}

TEST_CASE("the help knows everything that is on the panel") {
    auto e = makeEngine();
    const ControlTargets targets(*e);
    for (const auto& [id, t] : targets.all()) {
        CAPTURE(id);
        CHECK(findHelp(id));
    }
    // A knob whose text is only that of its card would leave the user wondering.
    e->tracks().track(0).forEachGroup([&](const char*, ParamOwner& m) {
        for (int i = 0; i < m.paramCount(); ++i) {
            const std::string full = targets.idOf(&m, i);
            const std::string_view id = helpId(full);
            CAPTURE(full);
            const bool own = findHelp(id) && findHelp(id)->id == id;
            CHECK((own || id.ends_with(".on") || id == "loop.record"));
        }
    });
    std::set<std::string_view> ids;
    for (const HelpTopic& t : helpTopics()) {
        CAPTURE(std::string(t.id));
        CHECK(ids.insert(t.id).second);
        CHECK(findHelp(t.id) == &t);
        int depth = 0;
        for (const HelpTopic* at = helpParent(t); at && depth < 9; at = helpParent(*at)) ++depth;
        CHECK(depth < 4);
    }
    CHECK_FALSE(findHelp("nonsense"));
    CHECK_FALSE(findHelp(""));
}

TEST_CASE("in help mode, a click explains and changes nothing") {
    Panel p(1500, 2000);
    p.engine->tracks().setTrackCount(2);
    p.engine->tracks().track(0).notes().setParam(NoteSettings::PNotes, 3.f);
    p.state.prefs.showEffects = true;
    p.frame();
    p.state.help = true;
    p.frame();
    p.presets.markSaved(*p.engine);  // Close works in help mode too, and would ask
    const std::string before = dumpSetup(*p.engine);
    const bool playing = p.engine->clock().playing();
    std::set<std::string> explained;
    const float coarse = kSlowBuild ? 60.f : 24.f;
    for (float y = 5; y < 2000; y += coarse)
        for (float x = 5; x < 1000; x += coarse) {
            p.state.prefs.showTracks = p.state.prefs.showSong = p.state.prefs.showNotes = p.state.prefs.showSound = true;
            p.point(x, y);
            p.click();
            if (!p.state.help) p.state.help = true;  // that was the Help button
            CHECK(GImGui->OpenPopupStack.Size == 0);
            if (!p.state.helpTopic.empty()) {
                CAPTURE(p.state.helpTopic);
                CHECK(findHelp(p.state.helpTopic));
                explained.insert(std::string(helpId(p.state.helpTopic)));
            }
        }
    CHECK(dumpSetup(*p.engine) == before);
    CHECK(p.engine->clock().playing() == playing);
    CHECK(explained.size() > (kSlowBuild ? 40 : 75));
    // The picture in the help is clickable too. It scrolls the panel and lights up the part.
    p.state.helpTopic.clear();
    std::set<std::string> parts;
    for (const Spot& c : sweep(p, ImRect(1025, 0, 1500, 900), 1.f)) {
        p.state.helpTopic.clear();
        p.frame();
        if (p.point(c.x, c.y) != c.id) continue;
        p.click();
        if (!p.state.help) p.state.help = true;
        parts.insert(p.state.helpTopic);
    }
    CHECK(parts.size() > (kSlowBuild ? 15 : 24));
    CHECK(dumpSetup(*p.engine) == before);
}

TEST_CASE("mapping mode: a click on the panel and a move on the controller belong together") {
    constexpr const char* kPort = "APC mini mk2 Contr";
    Panel p(1300, 1000);
    p.engine->tracks().setTrackCount(3);
    p.controllers.use({kPort}, {});
    p.state.mapping = true;
    p.frame();
    p.frame();
    /// Click everywhere in an area until a target is chosen, and return it.
    const auto choose = [&](const ImRect& area, const std::string& wanted) {
        for (float y = area.Min.y; y < area.Max.y; y += 9)
            for (float x = area.Min.x; x < area.Max.x; x += 14) {
                p.point(x, y);
                p.click();
                p.state.prefs.showTracks = true;  // the click may have hit its header
                if (p.state.mapTarget == wanted) return true;
            }
        return false;
    };
    const std::string before = dumpSetup(*p.engine);
    REQUIRE(choose(ImRect(0, 130, 1300, 400), "voice2.loop.on"));
    CHECK(p.engine->tracks().selectedIndex() == 1);  // the click on its number came first, and shows the track
    p.engine->tracks().setSelected(0);
    CHECK(dumpSetup(*p.engine) == before);  // no click used a control
    CHECK(p.controllers.mapper().handle({0xB0, 50, 9}, kPort));
    p.frame();
    CHECK(p.state.mapTarget.empty());
    CHECK(p.controllers.controlsFor("voice2.loop.on") == "Fader 3, Pad 3-2");  // the pad is for track 10 too
    CHECK(p.state.mapNote.find("Fader 3") != std::string::npos);
    CHECK(p.controllers.maps().find("Akai APC mini mk2")->own);

    p.state.mapTarget = "voice1.mixer.level";
    p.controllers.mapper().handle(noteOnEvent(0, 0, 100), kPort);
    p.frame();
    CHECK(p.controllers.controlsFor("voice1.mixer.level") == "Pad 8-1, Fader 1");
    CHECK(p.state.mapNote.find("fader or knob") != std::string::npos);

    // A device without a map gets one, even if it was told to have none.
    p.controllers.use({kPort, "Keys"}, {{"Keys", kNoMap}});
    p.state.prefs.controllerMaps = {{"Keys", kNoMap}};
    p.state.mapTarget = "selected.filters.lp.cutoff";
    p.controllers.mapper().handle({0xB0, 21, 9}, "Keys");
    p.frame();
    CHECK(p.state.prefs.controllerMaps.empty());
    REQUIRE(p.controllers.mapOf("Keys"));
    CHECK(p.controllers.mapOf("Keys")->playsNotes);
    CHECK(p.controllers.controlsFor("selected.filters.lp.cutoff") == "Knob 21");
    REQUIRE(p.controllers.unassign("selected.filters.lp.cutoff"));
    CHECK(p.controllers.controlsFor("selected.filters.lp.cutoff").empty());
    REQUIRE(p.controllers.restore(kPort));
    CHECK(p.controllers.controlsFor("voice1.mixer.level") == "Fader 1");

    // The bar itself has no clashes either, and a controller's request for a new track is followed.
    sweep(p, ImRect(0, 0, 1300, 1000), 1.5f);
    p.state.mapping = false;
    p.frame();
    p.controllers.mapper().handle(noteOnEvent(0, 118, 127), kPort);
    p.frame();
    CHECK(p.engine->tracks().trackCount() == 4);
    p.controllers.mapper().handle(noteOnEvent(0, 117, 127), kPort);
    p.frame();
    CHECK(p.presets.current(3) != "Init");
    CHECK(p.presets.current(0) == "Init");
}

namespace {
/// Find a control anywhere on the panel by its label, or by the IDs that lead to it, and click it.
bool press(Panel& p, std::initializer_list<const char*> labels) {
    std::set<ImGuiID> ids;
    p.frame();
    for (const ImGuiWindow* w : GImGui->Windows) {
        ImGuiID id = w->ID;
        for (const char* label : labels) id = ImHashStr(label, 0, id);
        if (w->Active) ids.insert(id);
    }
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    for (float y = 4; y < size.y; y += 9)
        for (float x = 4; x < size.x; x += 20)
            if (ids.count(p.point(x, y))) {
                p.click();
                for (int i = 0; i < 4; ++i) p.frame();
                return true;
            }
    return false;
}
void waitForFiles(Panel& p) {
    p.frame();
    while (p.state.exports.job) p.frame();
}
void typeKey(Panel& p, ImGuiKey key) {
    for (const bool down : {true, false}) {
        ImGui::GetIO().AddKeyEvent(key, down);
        p.frame();
    }
}
}  // namespace

TEST_CASE("Save Project writes everything, and Import Project brings it back and can be undone") {
    Panel p(1300, 700);
    Looper& loop = p.engine->tracks().track(0).looper();
    loop.setParam(Looper::PBars, 0.f);
    loop.setNotes({{0, kLoopTicks, 60, 100}});
    p.engine->clock().setBpm(200.f);
    p.state.prefs.trackRecording[0].file.midi = true;
    p.state.prefs.controllerMaps["Pads"] = "Theirs";
    REQUIRE(press(p, {"Save Project"}));
    REQUIRE(GImGui->OpenPopupStack.Size == 1);
    ImGui::GetIO().AddInputCharactersUTF8("Dawn");
    p.frame();
    p.frame();
    typeKey(p, ImGuiKey_Enter);
    CHECK(p.state.exports.name == "Dawn");
    CHECK(GImGui->OpenPopupStack.Size == 0);
    waitForFiles(p);
    const auto projects = listProjects(userRecordingDir() / "Projects");
    REQUIRE(projects.size() == 1);
    CHECK(projects[0].name.ends_with("-Dawn"));
    for (const char* file : {"project.json", "settings.json", "mix.wav", "tracks/1-Init.wav", "tracks/1-Init.mid", "tracks/1-Init.json"})
        CHECK(std::filesystem::exists(projects[0].path / file));
    const std::string music = dumpSetup(*p.engine);

    p.presets.clear(*p.engine);
    p.engine->clock().setBpm(90.f);
    p.state.prefs.trackRecording[0].file.midi = false;
    p.state.prefs.controllerMaps["Pads"] = "Mine";
    p.state.prefs.fontSize = 20;
    const std::string other = dumpSetup(*p.engine);
    REQUIRE(press(p, {"Import Project"}));
    REQUIRE(press(p, {projects[0].name.c_str(), "##row"}));
    CHECK(dumpSetup(*p.engine) == music);
    CHECK(p.state.prefs.trackRecording[0].file.midi);
    CHECK(p.state.prefs.controllerMaps["Pads"] == "Theirs");
    CHECK(p.state.prefs.fontSize == 20);

    REQUIRE(press(p, {"Import Project"}));
    REQUIRE(press(p, {"Bring back the tracks you had before"}));
    CHECK(dumpSetup(*p.engine) == other);
    CHECK_FALSE(p.state.prefs.trackRecording[0].file.midi);
    CHECK(p.state.prefs.controllerMaps["Pads"] == "Mine");

    // Dropped on the window: the folder, a file in it, one of its tracks, and something else.
    p.state.droppedPath = (projects[0].path / "project.json").string();
    p.frame();
    CHECK(dumpSetup(*p.engine) == music);
    p.state.droppedPath = (projects[0].path / "tracks" / "1-Init.json").string();
    p.frame();
    CHECK(p.engine->tracks().trackCount() == 2);
    CHECK(p.engine->tracks().track(1).looper().size() == 1);
    const std::string two = dumpSetup(*p.engine);
    p.state.droppedPath = "/nowhere";
    p.frame();
    CHECK(dumpSetup(*p.engine) == two);
    CHECK(p.state.message.find("isn't a Synthia project") != std::string::npos);
}

TEST_CASE("Export Track writes one track, and Import Track adds it behind the others") {
    Panel p(1300, 700);
    p.presets.load(*p.engine, 0, "House Piano");
    Looper& loop = p.engine->tracks().track(0).looper();
    loop.setParam(Looper::PBars, 0.f);
    loop.setNotes({{0, kLoopTicks, 60, 100}});
    REQUIRE(press(p, {"Export Track"}));
    waitForFiles(p);
    const auto tracks = listTracks(userRecordingDir() / "Tracks");
    REQUIRE(tracks.size() == 1);
    for (const char* ending : {".json", ".mid", ".wav"}) CHECK(std::filesystem::exists(tracks[0].path / (tracks[0].name + ending)));
    REQUIRE(press(p, {"Import Track…"}));
    REQUIRE(press(p, {tracks[0].name.c_str(), "##row"}));
    CHECK(p.engine->tracks().trackCount() == 2);
    CHECK(p.presets.current(1) == "House Piano");
    // With all tracks in use there is no room for another.
    p.engine->tracks().setTrackCount(kMaxTracks);
    p.frame();
    press(p, {"Import Track…"});
    CHECK(GImGui->OpenPopupStack.Size == 0);
}

TEST_CASE("a mic track: add it, record a take in the song, clear it and bring it back") {
    Panel p(1300, 1200);
    p.frame();
    REQUIRE(press(p, {"+ Add a mic track"}));
    REQUIRE(p.engine->tracks().trackCount() == 2);
    Track& t = p.engine->tracks().track(1);
    CHECK(t.mic().on());
    CHECK(p.engine->tracks().selectedIndex() == 1);
    CHECK(p.presets.current(1) == "Clean Voice");
    // Only one row has a Rec for the microphone, and it needs one.
    const auto record = [&] {
        ImGui::GetIO().AddMousePosEvent(0, 0);
        p.frame();
        p.engine->tracks().setSelected(1);
        return press(p, {"Hear me"});
    };
    CHECK(record());
    CHECK(t.mic().hears());
    t.mic().setHears(false);

    p.host.mic.running = p.host.mic.wanted = true;
    p.host.mic.channels = 2;
    p.host.mic.devices = {"USB"};
    p.engine->clock().setBpm(240.f);
    t.looper().setParam(Looper::PBars, 0.f);
    p.engine->song().setOn(true);
    p.engine->song().lane(0).set({{0, 4, 0}});
    p.engine->clock().playFrom(4.0);
    std::array<float, 256> in{};
    in.fill(0.25f);
    const auto play = [&](int blocks) {
        std::vector<float> out(512);
        for (int i = 0; i < blocks; ++i) {
            p.engine->pushMic(in);
            p.engine->process(out.data(), 256, nullptr, 0);
        }
        p.frame();
    };
    play(4);
    p.engine->record(1, true);
    play(20);
    CHECK(p.engine->song().lane(1).blocks() == SongBlocks{{1, 1, 0}});
    play(240);
    CHECK_FALSE(t.looper().recording());
    CHECK(t.loopFilled(0));
    CHECK(p.state.micLevel > 0.1f);
    p.engine->clock().setPlaying(false);
    play(4);
    // The clicks go to the track that is asked for: both rows have a Clear, but the first one is empty and disabled.
    REQUIRE(press(p, {"###clear"}));
    if (t.loopFilled(0)) t.clearLoop(0);
    CHECK(t.mic().takes().hasBefore(0));

    // Everything on the panel of a mic track can be used, explained and assigned.
    p.frame();
    CHECK(sweep(p, ImRect(0, 0, 1300, 1200)).size() > (kSlowBuild ? 40 : 80));
    for (const Spot& c : sweep(p, ImRect(0, 0, 1300, 200))) {
        p.presets.clear(*p.engine);
        p.presets.addTrack(*p.engine, true);
        p.frame();
        if (p.point(c.x, c.y) != c.id) continue;
        p.click();
        if (GImGui->OpenPopupStack.empty()) continue;
        if (const ImGuiWindow* w = GImGui->OpenPopupStack.back().Window) sweep(p, w->Rect());
        p.closePopups();
    }
}

TEST_CASE("a mic track fits into narrow windows, and its help knows everything") {
    for (const float width : {500.f, 800.f, 1500.f}) {
        Panel p(width, 1500);
        p.presets.addTrack(*p.engine, true);
        p.engine->tracks().track(1).mic().takes().set(0, std::make_shared<Take>("t", 48000, 48000.f, 100.f));
        for (int i = 0; i < 4; ++i) p.frame();
        const SoundLayout l = micLayout(width - 40.f, 13.f);
        std::vector<Box> all{l.noise, l.oscillator, l.amp, l.filterFrame, l.chain, l.output, l.lfo2};
        for (std::size_t i = 0; i < all.size(); ++i) {
            CHECK(all[i].w > 0.f);
            CHECK(all[i].right() <= width);
            CHECK(all[i].bottom() <= l.height + 1.f);
            for (std::size_t k = 0; k < i; ++k)
                CHECK_FALSE((all[i].x < all[k].right() - 0.5f && all[k].x < all[i].right() - 0.5f && all[i].y < all[k].bottom() - 0.5f && all[k].y < all[i].bottom() - 0.5f));
        }
        p.state.help = true;
        for (int i = 0; i < 3; ++i) p.frame();
    }
    for (const char* id : {"mic", "mic.level", "mic.hear", "mic.take", "mic.delay", "voices.add.mic", "voice2.mic.hear"}) CHECK(findHelp(id));
}

namespace {
const ImGuiWindow* editorOf(Panel& p) {
    p.frame();
    for (const ImGuiWindow* w : GImGui->Windows)
        if (w->Active && std::string(w->Name).ends_with("###sound editor")) return w;
    return nullptr;
}
/// Click a button of the sound editor.
bool use(Panel& p, const char* label) {
    const ImGuiWindow* w = editorOf(p);
    REQUIRE(w);
    const ImGuiID id = ImHashStr(label, 0, w->ID);
    // From below, because the picture at the top is large and has no buttons.
    for (float y = w->Pos.y + w->Size.y - 4; y > w->Pos.y; y -= 11)
        for (float x = w->Pos.x + 4; x < w->Pos.x + w->Size.x; x += 20) {
            if (p.point(x, y) != id) continue;
            p.click();
            for (int i = 0; i < 4; ++i) p.frame();
            return true;
        }
    return false;
}
/// Where a control of the sound editor is on the screen.
ImRect areaOf(Panel& p, const char* label) {
    const ImGuiWindow* w = editorOf(p);
    REQUIRE(w);
    const ImGuiID id = ImHashStr(label, 0, w->ID);
    ImRect area(1e9f, 1e9f, -1e9f, -1e9f);
    for (float y = w->Pos.y + 2; y < w->Pos.y + w->Size.y; y += 16)
        for (float x = w->Pos.x + 2; x < w->Pos.x + w->Size.x; x += 8)
            if (p.point(x, y) == id) area.Add(ImVec2(x, y));
    REQUIRE(area.Min.x < area.Max.x);
    return area;
}
void drag(Panel& p, ImVec2 from, ImVec2 to) {
    p.point(from.x, from.y);
    ImGui::GetIO().AddMouseButtonEvent(0, true);
    p.frame();
    p.point(0.5f * (from.x + to.x), to.y);
    p.point(to.x, to.y);
    ImGui::GetIO().AddMouseButtonEvent(0, false);
    p.frame();
    for (int i = 0; i < 30; ++i) p.frame();  // so that the next press isn't the second of two
}
void shortcut(Panel& p, ImGuiKey key) {
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
    typeKey(p, key);
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
    p.frame();
}
}  // namespace

TEST_CASE("a take is edited with the mouse and with keys, plays at once, and can be undone") {
    Panel p(1300, 1000);
    p.presets.addTrack(*p.engine, true);
    Track& t = p.engine->tracks().track(1);
    const auto original = std::make_shared<Take>("t", 96000, 48000.f, 120.f);
    for (int i = 0; i < 96000; ++i) original->put(i, 0.25f);
    t.mic().takes().set(0, original);
    const auto now = [&] { return t.mic().takes().get(0); };
    REQUIRE(press(p, {"Edit"}));
    REQUIRE(p.state.soundEditor.open);
    REQUIRE(p.state.soundEditor.track == 1);
    CHECK(now() == original);  // looking changes nothing

    const ImRect area = areaOf(p, "sound");
    const auto at = [&](float share) { return ImVec2(area.Min.x + share * area.GetWidth(), area.GetCenter().y); };
    drag(p, at(0.25f), at(0.5f));
    const PanelState::SoundEditor::Session& v = p.state.soundEditor.sessions.at({1, 0});
    CHECK(v.selection.from == doctest::Approx(24000).epsilon(0.03));
    CHECK(v.selection.to == doctest::Approx(48000).epsilon(0.03));
    drag(p, at(0.5f), at(0.75f));  // take hold of its right end
    CHECK(v.selection.from == doctest::Approx(24000).epsilon(0.03));
    CHECK(v.selection.to == doctest::Approx(72000).epsilon(0.03));

    REQUIRE(use(p, "Silence"));
    CHECK(now() != original);
    CHECK(now()->id() != original->id());
    CHECK(validTakeId(now()->id()));
    CHECK(now()->frames() == 96000);
    CHECK(now()->at(12000) == 0.25f);
    CHECK(now()->at(48000) == 0.f);
    CHECK(now()->at(84000) == 0.25f);
    CHECK(original->at(48000) == 0.25f);
    REQUIRE(use(p, "Louder"));
    REQUIRE(use(p, "Undo"));
    REQUIRE(use(p, "Undo"));
    CHECK(now() == original);
    REQUIRE(use(p, "Redo"));
    CHECK(now()->at(48000) == 0.f);
    shortcut(p, ImGuiKey_Z);
    CHECK(now() == original);

    // Cut out: the rest moves up, and the take is as long as before.
    typeKey(p, ImGuiKey_Delete);
    CHECK(now()->frames() == 96000);
    CHECK(now()->at(40000) == 0.25f);
    CHECK(now()->at(60000) == 0.f);
    CHECK(v.selection.frames() == 0);
    shortcut(p, ImGuiKey_Z);

    // Copy and paste, and everything at once.
    drag(p, at(0.f), at(0.1f));
    REQUIRE(use(p, "Silence"));
    shortcut(p, ImGuiKey_C);
    p.point(at(0.5f).x, at(0.5f).y);
    p.click();
    shortcut(p, ImGuiKey_V);
    CHECK(now()->at(50000) == 0.f);
    CHECK(now()->at(47000) == 0.25f);
    CHECK(now()->at(70000) == 0.25f);
    for (int i = 0; i < 3; ++i) shortcut(p, ImGuiKey_Z);
    CHECK(now() == original);
    shortcut(p, ImGuiKey_A);
    REQUIRE(use(p, "Loudest"));
    CHECK(now()->at(48000) == doctest::Approx(0.891).epsilon(0.001));
    REQUIRE(use(p, "Later"));
    CHECK(now()->at(200) == 0.f);
    CHECK(now()->at(1000) == doctest::Approx(0.891).epsilon(0.001));

    // Space plays the loop, and the wheel looks closer.
    typeKey(p, ImGuiKey_Space);
    CHECK(p.engine->clock().playing());
    CHECK(t.looper().on());
    typeKey(p, ImGuiKey_Space);
    CHECK_FALSE(t.looper().on());
    p.point(at(0.5f).x, at(0.5f).y);
    ImGui::GetIO().AddMouseWheelEvent(0.f, 3.f);
    p.frame();
    p.frame();
    CHECK(v.to - v.from < 60000.0);
    CHECK(v.from < 48000.0);
    CHECK(v.to > 48000.0);
    REQUIRE(use(p, "Show all"));
    CHECK(v.to - v.from == 96000.0);

    // The take before the editing is what can be brought back, not a step of it.
    CHECK_FALSE(t.mic().takes().hasBefore(0));
    // While a new one is recorded there is nothing to edit, and a take that comes from elsewhere starts afresh.
    now()->setOpen(true);
    p.frame();
    now()->setOpen(false);
    t.mic().takes().set(0, std::make_shared<Take>("u", 48000, 48000.f, 120.f));
    p.frame();
    CHECK_FALSE(v.history.canUndo());
    t.mic().takes().set(0, nullptr);
    p.frame();
    typeKey(p, ImGuiKey_Escape);
    CHECK(p.state.soundEditor.open);  // it had nothing to edit, so it didn't take the key
    REQUIRE(use(p, "Done"));
    CHECK_FALSE(p.state.soundEditor.open);
}

TEST_CASE("a recording of the mix is edited, played in part and saved") {
    Panel p(1300, 1000);
    std::vector<float> out(512);
    const auto run = [&](int blocks) {
        for (int i = 0; i < blocks; ++i) p.engine->process(out.data(), 256, nullptr, 0);
        p.recorder.settle();
        p.frame();
    };
    p.frame();
    p.engine->clock().setPlaying(false);
    p.engine->pushMidi(noteOnEvent(0, 60, 100));
    p.recorder.recordMix(true);
    run(375);  // two seconds
    p.recorder.recordMix(false);
    run(2);
    p.engine->pushMidi(noteOffEvent(0, 60));
    run(600);
    const auto path = p.recorder.chosen();
    REQUIRE(press(p, {"tape", "Edit"}));
    REQUIRE(p.state.soundEditor.open);
    CHECK(p.state.soundEditor.track == -1);
    const ImRect area = areaOf(p, "sound");
    const auto at = [&](float share) { return ImVec2(area.Min.x + share * area.GetWidth(), area.GetCenter().y); };
    drag(p, at(0.25f), at(0.75f));
    REQUIRE(use(p, "###play"));
    p.recorder.settle();
    run(4);
    CHECK(p.recorder.playing());
    run(200);
    CHECK_FALSE(p.recorder.playing());
    CHECK(p.recorder.position() == doctest::Approx(1.5).epsilon(0.03));
    REQUIRE(use(p, "Keep"));
    CHECK(p.recorder.edited());
    CHECK(p.recorder.length() == doctest::Approx(1.0).epsilon(0.03));
    REQUIRE(use(p, "Fade out"));
    p.recorder.settle();
    REQUIRE(use(p, "Save as a new recording"));
    p.recorder.settle();
    for (int i = 0; i < 3; ++i) p.frame();
    CHECK_FALSE(p.recorder.edited());
    CHECK(p.recorder.chosen() != path);
    CHECK(std::filesystem::exists(path));
    CHECK(p.recorder.length() == doctest::Approx(1.0).epsilon(0.03));
    CHECK(p.state.message.find("Saved your edits") != std::string::npos);
    typeKey(p, ImGuiKey_Escape);
    CHECK_FALSE(p.state.soundEditor.open);
}

TEST_CASE("the editor fits into every window, its controls differ, and it changes nothing in help mode") {
    for (const float width : {480.f, 900.f, 1500.f}) {
        CAPTURE(width);
        Panel p(width, 800);
        p.presets.addTrack(*p.engine, true);
        const auto take = std::make_shared<Take>("t", 48000, 48000.f, 100.f);
        p.engine->tracks().track(1).mic().takes().set(0, take);
        p.state.soundEditor.open = p.state.soundEditor.appeared = true;
        p.state.soundEditor.track = 1;
        for (int i = 0; i < 4; ++i) p.frame();
        const ImGuiWindow* w = GImGui->NavWindow;
        REQUIRE(w);
        REQUIRE(std::string(w->Name).ends_with("###sound editor"));
        CHECK(w->Pos.x >= 0.f);
        CHECK(w->Pos.y >= 0.f);
        CHECK(w->Pos.x + w->Size.x <= width);
        CHECK(w->Pos.y + w->Size.y <= 800.f);
        CHECK(w->ContentSize.x <= w->Size.x);
        CHECK(w->ContentSize.y <= w->Size.y);
        CHECK(sweep(p, w->Rect()).size() >= (kSlowBuild ? 8 : 16));
        p.state.help = true;
        for (int i = 0; i < 2; ++i) p.frame();
        for (const Spot& c : sweep(p, w->Rect(), 2.f)) {
            p.point(c.x, c.y);
            p.click();
        }
        CHECK(p.engine->tracks().track(1).mic().takes().get(0) == take);
    }
    for (const char* id : {"edit", "edit.picture", "edit.tools"}) CHECK(findHelp(id));
}

namespace {
/// Click into the first text field of the panel, which is the name of the first track.
ImGuiID findTextField(Panel& p) {
    for (float y = 40; y < 400; y += 9) {
        const ImGuiID id = p.point(60, y);
        if (!id) continue;
        const ImGuiWindow* w = GImGui->HoveredWindow;
        if (!w || std::string(w->Name).find("track") == std::string::npos) continue;
        p.click();
        return ImGui::GetIO().WantTextInput ? id : 0;
    }
    return 0;
}
}  // namespace

TEST_CASE("a track is named and noted in the row above its controls, and typing plays nothing") {
    for (const float width : {500.f, 1500.f}) {
        Panel p(width, 1200);
        p.frame();
        REQUIRE(findTextField(p));
        const bool playing = p.engine->clock().playing();
        ImGui::GetIO().AddInputCharactersUTF8("Süd bass");
        p.frame();
        typeKey(p, ImGuiKey_Space);
        typeKey(p, ImGuiKey_Z);
        CHECK(p.engine->lastNote() < 0);
        CHECK(p.engine->clock().playing() == playing);
        typeKey(p, ImGuiKey_Tab);
        p.frame();
        ImGui::GetIO().AddInputCharactersUTF8("louder");
        p.frame();
        typeKey(p, ImGuiKey_Enter);
        const TrackLabel& label = p.engine->tracks().track(0).label();
        CHECK(label.name == "Süd bass");
        CHECK(label.remark == "louder");
        CHECK_FALSE(ImGui::GetIO().WantTextInput);
    }
    for (const char* id : {"track.name", "track.note"}) CHECK(findHelp(id));
}

TEST_CASE("the visualizer is on the panel, explains its ranges, and costs nothing while it is folded") {
    for (const float width : {500.f, 1500.f}) {
        CAPTURE(width);
        Panel p(width, 1600);
        p.presets.clear(*p.engine);
        p.state.prefs.showTracks = p.state.prefs.showNotes = p.state.prefs.showSound = p.state.prefs.showEffects = p.state.prefs.showSong = false;
        p.frame();
        render(*p.engine, 48000 / 8, {noteOnEvent(0, 48, 100)});
        for (int i = 0; i < 12; ++i) {
            p.frame();
            render(*p.engine, 800);
        }
        CHECK(p.state.mixPicture.balance().heard);
        CHECK(p.state.toneRange == -1);
        // A click on a range explains it, a second one goes back.
        const ImGuiID mids = [&] {
            for (float y = 60; y < 900; y += 9)
                for (float x = 20; x < width; x += 25) {
                    const ImGuiID id = p.point(x, y);
                    if (!id) continue;
                    if (GImGui->HoveredWindow && GImGui->HoveredWindow->GetID("Mids") == id) return id;
                }
            return ImGuiID{0};
        }();
        REQUIRE(mids);
        p.click();
        CHECK(p.state.toneRange == 3);
        p.click();
        CHECK(p.state.toneRange == -1);

        p.state.prefs.showVisualizer = false;
        p.frame();
        render(*p.engine, 4800);
        MixFrame f;
        CHECK_FALSE(p.engine->mixTap().pop(f));
    }
}

TEST_CASE("a click on a track's color offers others") {
    Panel p(1500, 1200);
    p.presets.clear(*p.engine);
    p.frame();
    const auto color = [&] { return p.engine->tracks().track(0).label().color; };
    CHECK(color() == kTrackColors[0]);
    // It is the first control of the track.
    ImGuiID found = 0;
    for (float y = 60; y < 300 && !found; y += 5)
        if (p.point(28, y) && GImGui->HoveredWindow && GImGui->HoveredWindow->GetID("color") == p.point(28, y)) found = p.point(28, y);
    REQUIRE(found);
    p.click();
    REQUIRE(GImGui->OpenPopupStack.Size == 1);
    const ImRect menu = GImGui->OpenPopupStack.back().Window->Rect();
    // Go along the two rows of colors.
    std::set<Rgb> seen;
    for (const float y : {35.f, 62.f})
        for (float x = menu.Min.x + 14; x < menu.Max.x; x += 12) {
            p.point(x, menu.Min.y + y);
            p.click();
            seen.insert(color().value());
        }
    CHECK(seen.size() == kTrackColors.size());
}

TEST_CASE("the boxes in the visualizer and the mutes of the mixer are the same switches") {
    Panel p(1500, 1600);
    p.presets.clear(*p.engine);
    p.presets.addTrack(*p.engine, false);
    p.state.prefs.showTracks = p.state.prefs.showNotes = p.state.prefs.showSound = p.state.prefs.showEffects = p.state.prefs.showSong = false;
    p.frame();
    FinalMixer& mix = p.engine->tracks().mixer();
    // Every control with one of these names, from top to bottom: the visualizer is above the mixer.
    const auto spots = [&](const char* name) {
        std::vector<ImVec2> out;
        std::set<ImGuiID> seen;
        for (float y = 60; y < 1600; y += 7)
            for (float x = 14; x < 1100; x += 12) {
                const ImGuiID id = p.point(x, y);
                if (!id || seen.count(id) || !GImGui->HoveredWindow) continue;
                for (const ImGuiID parent : {GImGui->HoveredWindow->GetID("master"), GImGui->HoveredWindow->GetID("full mix"), GImGui->HoveredWindow->GetID(0), GImGui->HoveredWindow->GetID(1)})
                    if (ImHashStr(name, 0, parent) == id) {
                        seen.insert(id);
                        out.emplace_back(x, y);
                    }
            }
        return out;
    };
    const std::vector<ImVec2> boxes = spots("switch"), mutes = spots("M");
    REQUIRE(boxes.size() == 3);  // the full mix and two tracks
    REQUIRE(mutes.size() == 3);  // two tracks and the master
    const auto click = [&](ImVec2 at) {
        p.point(at.x, at.y);
        p.click();
        p.frame();
    };
    click(boxes[2]);
    CHECK(mix.muted(1));
    CHECK_FALSE(mix.muted(0));
    CHECK_FALSE(p.state.mixPicture.audible(1));
    click(mutes[1]);
    CHECK_FALSE(mix.muted(1));
    CHECK(p.state.mixPicture.audible(1));
    click(mutes[0]);
    CHECK(mix.muted(0));
    CHECK_FALSE(p.state.mixPicture.audible(0));
    click(boxes[1]);
    CHECK_FALSE(mix.muted(0));
    click(boxes[0]);
    CHECK(p.engine->muted());
    CHECK_FALSE(p.state.mixPicture.audible(0));
    click(mutes[2]);
    CHECK_FALSE(p.engine->muted());
    CHECK(p.state.mixPicture.audible(0));
}

TEST_CASE("New Project asks only when something would be lost") {
    for (const float width : {500.f, 1500.f}) {
        CAPTURE(width);
        Panel p(width, 900);
        p.presets.clear(*p.engine);
        p.frame();
        const std::string fresh = dumpSetup(*p.engine);
        REQUIRE(press(p, {"New Project"}));
        CHECK(GImGui->OpenPopupStack.Size == 0);
        CHECK(p.state.message == "This is a new project.");

        const auto work = [&] {
            p.engine->tracks().track(0).looper().setNotes({{0, kLoopTicks, 60, 100}});
            p.engine->tracks().mixer().setTrackLevelDb(0, -20.f);
            p.engine->clock().setPlaying(true);
            p.engine->setMuted(true);
            return dumpSetup(*p.engine);
        };
        const std::string worked = work();
        REQUIRE(press(p, {"New Project"}));
        REQUIRE(GImGui->OpenPopupStack.Size == 1);
        CHECK(dumpSetup(*p.engine) == worked);
        REQUIRE(press(p, {"Cancel"}));
        CHECK(GImGui->OpenPopupStack.Size == 0);
        CHECK(dumpSetup(*p.engine) == worked);

        // Escape is the same as Cancel, and leaves no question behind.
        REQUIRE(press(p, {"New Project"}));
        typeKey(p, ImGuiKey_Escape);
        p.frame();
        CHECK(GImGui->OpenPopupStack.Size == 0);
        CHECK(p.state.leaving.step == PanelState::Leaving::Step::None);
        CHECK(dumpSetup(*p.engine) == worked);

        REQUIRE(press(p, {"New Project"}));
        REQUIRE(press(p, {"Don't save"}));
        CHECK(GImGui->OpenPopupStack.Size == 0);
        CHECK(dumpSetup(*p.engine) == fresh);
        CHECK_FALSE(p.engine->clock().playing());
        CHECK_FALSE(p.engine->muted());
        CHECK_FALSE(p.state.quit);
        p.presets.restoreTracks(*p.engine);
        CHECK(dumpSetup(*p.engine) == worked);

        // Saving first: without a saved project, nothing is cleared.
        REQUIRE(press(p, {"New Project"}));
        REQUIRE(press(p, {"Save first"}));
        REQUIRE(GImGui->OpenPopupStack.Size == 1);
        p.closePopups();
        CHECK(p.state.leaving.step == PanelState::Leaving::Step::None);
        CHECK(dumpSetup(*p.engine) == worked);
        const auto before = listProjects(userRecordingDir() / "Projects").size();
        REQUIRE(press(p, {"New Project"}));
        REQUIRE(press(p, {"Save first"}));
        typeKey(p, ImGuiKey_Enter);
        p.frame();
        CHECK(listProjects(userRecordingDir() / "Projects").size() == before + 1);
        CHECK(dumpSetup(*p.engine) == fresh);
        CHECK(p.state.exports.name.empty());
        waitForFiles(p);
    }
}

TEST_CASE("Close ends Synthia, but neither unsaved work nor half-written files are lost by accident") {
    Panel p(1300, 900);
    p.presets.clear(*p.engine);
    p.frame();
    // The window's own button asks the same as the one in the corner.
    p.engine->tracks().track(0).looper().setParam(Looper::PBars, 0.f);
    p.engine->tracks().track(0).looper().setNotes({{0, kLoopTicks, 60, 100}});
    p.state.closeAsked = true;
    p.frame();
    CHECK_FALSE(p.state.quit);
    CHECK(GImGui->OpenPopupStack.Size == 1);
    p.state.closeAsked = true;  // impatient
    p.frame();
    CHECK_FALSE(p.state.quit);
    CHECK(GImGui->OpenPopupStack.Size == 1);
    REQUIRE(press(p, {"Cancel"}));
    CHECK_FALSE(p.state.quit);

    REQUIRE(press(p, {"Close"}));
    REQUIRE(press(p, {"Save first"}));
    typeKey(p, ImGuiKey_Enter);
    for (int i = 0; i < 2000 && !p.state.quit; ++i) {
        p.frame();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(p.state.quit);
    CHECK_FALSE(p.state.exports.job);
    const auto projects = listProjects(userRecordingDir() / "Projects");
    REQUIRE_FALSE(projects.empty());

    // Saved already: it just closes.
    p.state.quit = false;
    REQUIRE(press(p, {"Close"}));
    CHECK(p.state.quit);
    p.state.quit = false;
    p.engine->clock().setBpm(77.f);
    REQUIRE(press(p, {"Close"}));
    CHECK_FALSE(p.state.quit);
    REQUIRE(press(p, {"Don't save"}));
    CHECK(p.state.quit);
}
