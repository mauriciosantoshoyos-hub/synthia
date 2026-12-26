// SPDX-License-Identifier: GPL-3.0-or-later
// The whole panel, drawn without a window and used with a pretend mouse.
#include "doctest.h"
#include "gui/app.h"
#include "gui/help_text.h"
#include "gui/theme.h"
#include "helpers.h"
#include "imgui_internal.h"

#include <set>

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
        setenv("XDG_MUSIC_DIR", user.path().c_str(), 1);  // clicks on Record must not write into a real home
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
        p.engine->voices().setVoiceCount(3);
        p.engine->voices().setSelected(0);
        p.engine->voices().voice(0).notes().setParam(NoteSettings::PNotes, 3.f);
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
    p.engine->clock().setPlaying(true);
    escape();
    CHECK(GImGui->OpenPopupStack.Size == 0);
    CHECK(p.engine->clock().playing());
    escape();
    CHECK_FALSE(p.engine->clock().playing());
}

TEST_CASE("the sequencer's Play button switches it on and starts at step 1, and Stop stops it") {
    Panel p(1300, 900);
    p.frame();
    Sequencer& seq = p.engine->voices().voice(0).seq();
    render(*p.engine, 40000);  // the transport runs from the start, so it is somewhere in the middle by now
    const auto press = [&] {
        for (const Spot& c : sweep(p, ImRect(300, 60, 1300, 260), 1.f)) {
            const bool on = seq.on(), playing = p.engine->clock().playing();
            p.point(c.x, c.y);
            if (std::string(GImGui->HoveredWindow ? GImGui->HoveredWindow->Name : "").find("seq") == std::string::npos) continue;
            if (c.id != GImGui->HoveredWindow->GetID(on && playing ? "■ Stop##play" : "▶ Play##play")) continue;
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
    p.engine->voices().voice(0).looper().setParam(Looper::POn, 1.f);
    REQUIRE(press());
    CHECK_FALSE(seq.on());
    CHECK(p.engine->clock().playing());
    p.engine->voices().voice(0).looper().setParam(Looper::POn, 0.f);
    REQUIRE(press());
    REQUIRE(press());
    CHECK_FALSE(p.engine->clock().playing());
}

TEST_CASE("rows of notes: a click fills them, and rows that the track can't play don't react") {
    Panel p(1300, 1200);
    Voice& v = p.engine->voices().voice(0);
    v.notes().setParam(NoteSettings::PNotes, 2.f);
    for (int row = 0; row < 4; ++row) v.seq().setStep(0, {true, static_cast<uint8_t>(60 + row), 100, 0.5f}, row);
    p.frame();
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
        CHECK(v.seq().step(0, 2) == SeqStep{true, 62, 100, 0.5f});
        CHECK(v.seq().step(0, 3) == SeqStep{true, 63, 100, 0.5f});
    }
    CHECK(changed == 1);
}

TEST_CASE("the help knows everything that is on the panel") {
    auto e = makeEngine();
    const ControlTargets targets(*e);
    for (const auto& [id, t] : targets.all()) {
        CAPTURE(id);
        CHECK(findHelp(id));
    }
    // A knob whose text is only that of its card would leave the user wondering.
    e->voices().voice(0).forEachGroup([&](const char*, ParamOwner& m) {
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
    p.engine->voices().setVoiceCount(2);
    p.engine->voices().voice(0).notes().setParam(NoteSettings::PNotes, 3.f);
    p.state.prefs.showEffects = true;
    p.frame();
    p.state.help = true;
    p.frame();
    const std::string before = dumpSetup(*p.engine);
    const bool playing = p.engine->clock().playing();
    std::set<std::string> explained;
    const float coarse = kSlowBuild ? 60.f : 24.f;
    for (float y = 5; y < 2000; y += coarse)
        for (float x = 5; x < 1000; x += coarse) {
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
    p.engine->voices().setVoiceCount(3);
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
                p.state.prefs.showVoices = true;  // the click may have hit its header
                if (p.state.mapTarget == wanted) return true;
            }
        return false;
    };
    const std::string before = dumpSetup(*p.engine);
    REQUIRE(choose(ImRect(0, 130, 1300, 400), "voice2.loop.on"));
    CHECK(p.engine->voices().selectedIndex() == 1);  // the click on its number came first, and shows the voice
    p.engine->voices().setSelected(0);
    CHECK(dumpSetup(*p.engine) == before);  // no click used a control
    CHECK(p.controllers.mapper().handle({0xB0, 50, 9}, kPort));
    p.frame();
    CHECK(p.state.mapTarget.empty());
    CHECK(p.controllers.controlsFor("voice2.loop.on") == "Fader 3");
    CHECK(p.state.mapNote.find("Fader 3") != std::string::npos);
    CHECK(p.controllers.maps().find("Akai APC mini mk2")->own);

    p.state.mapTarget = "voice1.mixer.level";
    p.controllers.mapper().handle(noteOnEvent(0, 0, 100), kPort);
    p.frame();
    CHECK(p.controllers.controlsFor("voice1.mixer.level") == "Pad 8-1");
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

    // The bar itself has no clashes either, and a controller's request for a new voice is followed.
    sweep(p, ImRect(0, 0, 1300, 1000), 1.5f);
    p.state.mapping = false;
    p.frame();
    p.controllers.mapper().handle(noteOnEvent(0, 118, 127), kPort);
    p.frame();
    CHECK(p.engine->voices().voiceCount() == 4);
    p.controllers.mapper().handle(noteOnEvent(0, 117, 127), kPort);
    p.frame();
    CHECK(p.presets.current(3) != "Init");
    CHECK(p.presets.current(0) == "Init");
}
