// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/theme.h"

#include "core/dsp.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace synth {
namespace {

constexpr ImVec4 rgb(uint32_t hex) {
    return {static_cast<float>((hex >> 16) & 255u) / 255.f, static_cast<float>((hex >> 8) & 255u) / 255.f,
            static_cast<float>(hex & 255u) / 255.f, 1.f};
}

constexpr Theme kDark{
    true,
    rgb(0x0E1013), rgb(0x191C21), rgb(0x343A43),
    rgb(0xF0EEE9), rgb(0xA9AFB8),
    rgb(0xF2A33A), rgb(0x1D1405),
    rgb(0x2B3038), rgb(0x3B424D),
    rgb(0x3A4048), rgb(0x565E69),
    rgb(0x0B0D10), rgb(0x2C323A),
    rgb(0xF2A33A), rgb(0x7FD491), rgb(0x0C1F11),
    rgb(0x7A2630), rgb(0xFFE9EA),
    rgb(0xF0626A), rgb(0x240507),
    {
        {rgb(0x2A2119), rgb(0x5B4630), rgb(0xF3BC85)},   // sources
        {rgb(0x272519), rgb(0x524D33), rgb(0xE8DDA9)},   // levels
        {rgb(0x182430), rgb(0x35506A), rgb(0x9CCBF7)},   // filters
        {rgb(0x18281F), rgb(0x365A44), rgb(0x9FE0B2)},   // modulators
        {rgb(0x261F33), rgb(0x4F4168), rgb(0xCDB2F5)},   // effects
        {rgb(0x162829), rgb(0x31595B), rgb(0x8EDADA)},   // note input
    },
};

// Warm paper after Solarized Light, with darker inks: the original's grays are too faint for small text.
constexpr Theme kLight{
    false,
    rgb(0xFDF6E3), rgb(0xF1EAD5), rgb(0xCBC3AB),
    rgb(0x0F2E37), rgb(0x46595F),
    rgb(0xB4470C), rgb(0xFFFFFF),
    rgb(0xE2DAC3), rgb(0xD3CAB0),
    rgb(0xFFFDF6), rgb(0xB9B097),
    rgb(0xFFFCF2), rgb(0xDDD5BE),
    rgb(0xB4470C), rgb(0x24702F), rgb(0xFFFFFF),
    rgb(0xA8232B), rgb(0xFFFFFF),
    rgb(0xC0232C), rgb(0xFFFFFF),
    {
        {rgb(0xF8E6CC), rgb(0xD9B98C), rgb(0x7A3E05)},
        {rgb(0xF3ECC9), rgb(0xCFC28A), rgb(0x5C4D00)},
        {rgb(0xDCEAF3), rgb(0x9FC0D6), rgb(0x0F4C75)},
        {rgb(0xDFF0DC), rgb(0xA3CBA0), rgb(0x1B5A28)},
        {rgb(0xEBE3F4), rgb(0xC0ADD8), rgb(0x54308A)},
        {rgb(0xDBF0EC), rgb(0x99CCC4), rgb(0x0B544F)},
    },
};

float luminance(ImVec4 c) {
    const auto linear = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * linear(c.x) + 0.7152f * linear(c.y) + 0.0722f * linear(c.z);
}

ImVec4 faded(ImVec4 c, float alpha) { return {c.x, c.y, c.z, alpha}; }

}  // namespace

Theme makeTheme(bool dark) { return dark ? kDark : kLight; }

float contrastRatio(ImVec4 a, ImVec4 b) {
    const float x = luminance(a), y = luminance(b);
    return (std::max(x, y) + 0.05f) / (std::min(x, y) + 0.05f);
}

ImVec4 standOut(ImVec4 color, ImVec4 background, float least) {
    const float to = luminance(background) > 0.18f ? 0.f : 1.f;
    for (int i = 0; i < 20 && contrastRatio(color, background) < least; ++i)
        color = {lerp(color.x, to, 0.1f), lerp(color.y, to, 0.1f), lerp(color.z, to, 0.1f), color.w};
    return color;
}

ImU32 packColor(ImVec4 c, float alpha) { return ImGui::ColorConvertFloat4ToU32(faded(c, c.w * alpha)); }

void applyStyle(const Theme& t, float em) {
    ImGuiStyle s;
    s.WindowRounding = 0.f;
    s.WindowBorderSize = 0.f;
    s.ChildRounding = 0.5f * em;
    s.PopupRounding = 0.5f * em;
    s.FrameRounding = 0.3f * em;
    s.GrabRounding = 0.3f * em;
    s.ScrollbarRounding = 0.5f * em;
    s.WindowPadding = ImVec2(0.75f * em, 0.6f * em);
    s.FramePadding = ImVec2(0.6f * em, 0.32f * em);
    s.ItemSpacing = ImVec2(0.5f * em, 0.45f * em);
    s.ItemInnerSpacing = ImVec2(0.4f * em, 0.3f * em);
    s.ScrollbarSize = 0.8f * em;
    s.GrabMinSize = 0.8f * em;
    s.HoverStationaryDelay = 0.35f;

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = t.text;
    c[ImGuiCol_TextDisabled] = t.muted;
    c[ImGuiCol_WindowBg] = t.background;
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = t.bar;
    c[ImGuiCol_Border] = t.border;
    c[ImGuiCol_FrameBg] = t.control;
    c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_FrameBgActive] = t.controlHover;
    c[ImGuiCol_Button] = t.control;
    c[ImGuiCol_ButtonHovered] = c[ImGuiCol_ButtonActive] = t.controlHover;
    c[ImGuiCol_Header] = faded(t.accent, 0.35f);
    c[ImGuiCol_HeaderHovered] = t.controlHover;
    c[ImGuiCol_HeaderActive] = t.controlHover;
    c[ImGuiCol_CheckMark] = t.accent;
    c[ImGuiCol_SliderGrab] = c[ImGuiCol_SliderGrabActive] = t.accent;
    c[ImGuiCol_Separator] = t.border;
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = faded(t.muted, 0.45f);
    c[ImGuiCol_ScrollbarGrabHovered] = faded(t.muted, 0.7f);
    c[ImGuiCol_ScrollbarGrabActive] = t.muted;
    c[ImGuiCol_TextSelectedBg] = faded(t.accent, 0.4f);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.45f);
    ImGui::GetStyle() = s;
}

}  // namespace synth
