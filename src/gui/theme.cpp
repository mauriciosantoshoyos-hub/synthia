// SPDX-License-Identifier: GPL-3.0-or-later
#include "theme.h"

namespace synth::theme {

static Colors g_colors;

const Colors& colors() { return g_colors; }

void apply() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 8.f;
    s.ChildRounding = 8.f;
    s.FrameRounding = 6.f;
    s.GrabRounding = 6.f;
    s.WindowPadding = ImVec2(14, 12);
    s.ItemSpacing = ImVec2(10, 8);
    s.ItemInnerSpacing = ImVec2(6, 4);
    s.ScrollbarSize = 12.f;
    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg] = g_colors.bg;
    c[ImGuiCol_ChildBg] = g_colors.panel;
    c[ImGuiCol_Text] = g_colors.text;
    c[ImGuiCol_Button] = ImVec4(0.18f, 0.20f, 0.24f, 1.f);
    c[ImGuiCol_ButtonHovered] = g_colors.accent;
    c[ImGuiCol_FrameBg] = ImVec4(0.12f, 0.14f, 0.18f, 1.f);
    c[ImGuiCol_Header] = ImVec4(0.18f, 0.20f, 0.24f, 1.f);
    c[ImGuiCol_TitleBg] = g_colors.bg;
    c[ImGuiCol_TitleBgActive] = g_colors.bg;
}

}  // namespace synth::theme
