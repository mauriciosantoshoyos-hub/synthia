// SPDX-License-Identifier: GPL-3.0-or-later
#include "theme.h"

#include "gui/prefs.h"

#include "implot.h"

#include <algorithm>

namespace synth::theme {
namespace {

Colors g_colors;
bool g_dark = true;
int g_font = UiPrefs::kFontDefault;

Colors darkPalette() {
    Colors c;
    return c;
}

Colors lightPalette() {
    // Solarized Light (Schoonover): cream paper, not white.
    const ImVec4 base3{253 / 255.f, 246 / 255.f, 227 / 255.f, 1.f};
    const ImVec4 base2{238 / 255.f, 232 / 255.f, 213 / 255.f, 1.f};
    const ImVec4 base1{147 / 255.f, 161 / 255.f, 161 / 255.f, 1.f};
    const ImVec4 base0{131 / 255.f, 148 / 255.f, 150 / 255.f, 1.f};
    const ImVec4 base01{88 / 255.f, 110 / 255.f, 117 / 255.f, 1.f};
    const ImVec4 yellow{181 / 255.f, 137 / 255.f, 0 / 255.f, 1.f};
    const ImVec4 orange{203 / 255.f, 75 / 255.f, 22 / 255.f, 1.f};
    const ImVec4 red{220 / 255.f, 50 / 255.f, 47 / 255.f, 1.f};
    const ImVec4 violet{108 / 255.f, 113 / 255.f, 196 / 255.f, 1.f};
    const ImVec4 cyan{42 / 255.f, 161 / 255.f, 152 / 255.f, 1.f};
    const ImVec4 green{133 / 255.f, 153 / 255.f, 0 / 255.f, 1.f};
    const ImVec4 blue{38 / 255.f, 139 / 255.f, 210 / 255.f, 1.f};
    auto tint = [&](ImVec4 a) {
        return ImVec4(base2.x * 0.72f + a.x * 0.28f, base2.y * 0.72f + a.y * 0.28f,
                      base2.z * 0.72f + a.z * 0.28f, 1.f);
    };
    Colors c;
    c.bg = base3;
    c.panel = base2;
    c.bar = {232 / 255.f, 226 / 255.f, 207 / 255.f, 1.f};
    c.osc = tint(yellow);
    c.env = tint(green);
    c.amp = tint(orange);
    c.note = tint(blue);
    c.filter = tint(cyan);
    c.fx = tint(violet);
    c.accent = orange;
    c.gold = yellow;
    c.mod = green;
    c.text = base01;
    c.muted = base0;
    c.onAccent = base3;
    c.button = base2;
    c.buttonOff = {0.86f, 0.82f, 0.72f, 1.f};
    c.frame = {0.90f, 0.86f, 0.76f, 1.f};
    c.border = {base1.x, base1.y, base1.z, 0.55f};
    c.popup = {base3.x, base3.y, base3.z, 0.98f};
    c.plotBg = {base3.x, base3.y, base3.z, 0.65f};
    c.error = red;
    return c;
}

}  // namespace

const Colors& colors() { return g_colors; }
bool dark() { return g_dark; }
int fontSize() { return g_font; }

void apply(bool darkTheme, int fontPx) {
    g_dark = darkTheme;
    g_font = std::clamp(fontPx, UiPrefs::kFontMin, UiPrefs::kFontMax);
    g_colors = g_dark ? darkPalette() : lightPalette();

    ImGuiStyle& s = ImGui::GetStyle();
    const float sc = std::clamp(static_cast<float>(g_font) / static_cast<float>(UiPrefs::kFontDefault), 0.5f, 2.f);
    s.WindowRounding = 0.f;
    s.ChildRounding = 10.f;
    s.FrameRounding = 5.f;
    s.GrabRounding = 5.f;
    s.PopupRounding = 8.f;
    s.ScrollbarRounding = 8.f;
    s.WindowPadding = ImVec2(16.f * sc, 12.f * sc);
    s.FramePadding = ImVec2(8.f * sc, 4.f * sc);
    s.ItemSpacing = ImVec2(8.f * sc, 6.f * sc);
    s.ItemInnerSpacing = ImVec2(6.f * sc, 4.f * sc);
    s.ScrollbarSize = std::max(10.f, 10.f * sc);
    s.GrabMinSize = std::max(10.f, 10.f * sc);
    s.ChildBorderSize = 1.f;

    const auto& g = g_colors;
    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg] = g.bg;
    c[ImGuiCol_ChildBg] = g.panel;
    c[ImGuiCol_PopupBg] = g.popup;
    c[ImGuiCol_Text] = g.text;
    c[ImGuiCol_TextDisabled] = g.muted;
    c[ImGuiCol_Border] = g.border;
    c[ImGuiCol_Button] = g.button;
    c[ImGuiCol_ButtonHovered] = ImVec4(g.accent.x, g.accent.y, g.accent.z, 0.55f);
    c[ImGuiCol_ButtonActive] = g.accent;
    c[ImGuiCol_FrameBg] = g.frame;
    c[ImGuiCol_FrameBgHovered] = g.button;
    c[ImGuiCol_FrameBgActive] = ImVec4(g.accent.x, g.accent.y, g.accent.z, 0.35f);
    c[ImGuiCol_Header] = g.button;
    c[ImGuiCol_HeaderHovered] = ImVec4(g.accent.x, g.accent.y, g.accent.z, 0.35f);
    c[ImGuiCol_HeaderActive] = g.accent;
    c[ImGuiCol_SliderGrab] = g.accent;
    c[ImGuiCol_SliderGrabActive] = g.gold;
    c[ImGuiCol_CheckMark] = g.accent;
    c[ImGuiCol_Separator] = g.border;
    c[ImGuiCol_TitleBg] = g.bg;
    c[ImGuiCol_TitleBgActive] = g.bg;
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(g.text.x, g.text.y, g.text.z, 0.22f);
    c[ImGuiCol_Tab] = g.button;
    c[ImGuiCol_TabHovered] = ImVec4(g.accent.x, g.accent.y, g.accent.z, 0.55f);
    c[ImGuiCol_TabSelected] = g.accent;
    c[ImGuiCol_ResizeGrip] = ImVec4(g.accent.x, g.accent.y, g.accent.z, 0.25f);
    c[ImGuiCol_ResizeGripHovered] = g.accent;

    ImPlotStyle& p = ImPlot::GetStyle();
    p.PlotPadding = ImVec2(4, 4);
    p.PlotBorderSize = 0.f;
    p.LineWeight = 1.8f;
    p.Colors[ImPlotCol_Line] = g.gold;
    p.Colors[ImPlotCol_Fill] = ImVec4(g.gold.x, g.gold.y, g.gold.z, 0.35f);
    p.Colors[ImPlotCol_FrameBg] = ImVec4(g.plotBg.x, g.plotBg.y, g.plotBg.z, 0.35f);
    p.Colors[ImPlotCol_PlotBg] = g.plotBg;
    p.Colors[ImPlotCol_PlotBorder] = ImVec4(0, 0, 0, 0);
    p.Colors[ImPlotCol_AxisBg] = ImVec4(0, 0, 0, 0);
    p.Colors[ImPlotCol_LegendBg] = ImVec4(0, 0, 0, 0);
    p.Colors[ImPlotCol_AxisText] = g.muted;
}

void apply() { apply(g_dark, g_font); }

}  // namespace synth::theme
