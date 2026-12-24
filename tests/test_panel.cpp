// SPDX-License-Identifier: GPL-3.0-or-later
// The whole panel, drawn without a window and used with a pretend mouse.
#include "doctest.h"
#include "gui/app.h"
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
    }
    ~Panel() { ImGui::DestroyContext(); }
    Panel(const Panel&) = delete;
    Panel& operator=(const Panel&) = delete;

    void frame() {
        ImGui::GetIO().DeltaTime = 1.f / 60.f;
        ImGui::NewFrame();
        drawPanel(state, *engine, presets, host, theme, fonts);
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
        p.engine->voices().setVoiceCount(3);
        p.engine->voices().setSelected(0);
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
        for (const Spot& c : sweep(p, ImRect(300, 60, 1300, 160), 1.f)) {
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
    REQUIRE(press());
    CHECK(seq.on());
    CHECK_FALSE(p.engine->clock().playing());
}
