// SPDX-License-Identifier: GPL-3.0-or-later
#include "widgets.h"

#include "core/dsp.h"
#include "imgui-knobs.h"
#include "theme.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace synth::ui {
namespace {

ImVec2 g_cardScreen;
ImVec2 g_cardSize;

void formatValue(char* out, int n, const ParamInfo& p, float v) {
    if (p.unit && std::strcmp(p.unit, "Hz") == 0) {
        if (v >= 1000.f)
            std::snprintf(out, n, "%.1f kHz", static_cast<double>(v / 1000.f));
        else
            std::snprintf(out, n, "%.0f Hz", static_cast<double>(v));
        return;
    }
    if (p.unit && (std::strcmp(p.unit, "s") == 0 || std::strcmp(p.unit, "ms") == 0)) {
        if (std::strcmp(p.unit, "s") == 0 && v < 1.f)
            std::snprintf(out, n, "%.0f ms", static_cast<double>(v * 1000.f));
        else
            std::snprintf(out, n, "%.2f %s", static_cast<double>(v), p.unit);
        return;
    }
    std::snprintf(out, n, "%.2f %s", static_cast<double>(v), p.unit ? p.unit : "");
}

}  // namespace

bool knob(const char* label, float* value, float min, float max, const char* fmt, bool logScale,
          float size) {
    if (!value) return false;
    const int flags = ImGuiKnobFlags_NoInput;
    if (logScale) {
        float t = logUnlerp(min, max, *value);
        const bool ch =
            ImGuiKnobs::Knob(label, &t, 0.f, 1.f, 0.f, fmt, ImGuiKnobVariant_WiperDot, size, flags);
        if (ch) *value = logLerp(min, max, t);
        return ch;
    }
    return ImGuiKnobs::Knob(label, value, min, max, 0.f, fmt, ImGuiKnobVariant_WiperDot, size, flags);
}

bool modeButtons(const char* id, int* current, const char* const* labels, int count) {
    bool changed = false;
    ImGui::PushID(id);
    const auto& col = theme::colors();
    for (int i = 0; i < count; ++i) {
        if (i) ImGui::SameLine(0, 4);
        const bool sel = (*current == i);
        if (sel) {
            ImGui::PushStyleColor(ImGuiCol_Button, col.accent);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, col.gold);
            ImGui::PushStyleColor(ImGuiCol_Text, col.onAccent);
        }
        const float h = ImGui::GetFrameHeight();
        const ImVec2 sz(ImGui::CalcTextSize(labels[i]).x + ImGui::GetStyle().FramePadding.x * 2.f + 8.f, h);
        if (ImGui::Button(labels[i], sz)) {
            *current = i;
            changed = true;
        }
        if (sel) ImGui::PopStyleColor(3);
    }
    ImGui::PopID();
    return changed;
}

void moduleCard(const char* title, ImVec4 color, ImVec2 size) {
    beginCard(title, size, color);
    cardTitle(title, nullptr);
}

bool toggle(const char* label, bool* on) { return onOff(label, on); }

bool onOff(const char* id, bool* on) {
    const auto& col = theme::colors();
    ImGui::PushID(id);
    const bool sel = on && *on;
    if (sel) {
        ImGui::PushStyleColor(ImGuiCol_Button, col.accent);
        ImGui::PushStyleColor(ImGuiCol_Text, col.onAccent);
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, col.buttonOff);
        ImGui::PushStyleColor(ImGuiCol_Text, col.muted);
    }
    const float h = ImGui::GetFrameHeight();
    const bool hit = ImGui::Button(sel ? "On" : "Off", ImVec2(ImGui::CalcTextSize("Off").x + 16.f, h));
    ImGui::PopStyleColor(2);
    if (hit && on) *on = !*on;
    ImGui::PopID();
    return hit;
}

void beginCard(const char* id, ImVec2 pos, ImVec2 size, ImVec4 bg) {
    ImGui::SetCursorPos(pos);
    beginCard(id, size, bg);
}

void beginCard(const char* id, ImVec2 size, ImVec4 bg) {
    g_cardSize = size;
    g_cardScreen = ImGui::GetCursorScreenPos();
    ImGuiChildFlags flags = ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding;
    if (size.y <= 0.f) flags |= ImGuiChildFlags_AutoResizeY;
    if (size.x <= 0.f) flags |= ImGuiChildFlags_AutoResizeX;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, bg);
    ImGui::PushStyleColor(ImGuiCol_Border, theme::colors().border);
    ImGui::BeginChild(id, size, flags);
    g_cardScreen = ImGui::GetWindowPos();
    if (size.x <= 0.f || size.y <= 0.f) g_cardSize = ImGui::GetWindowSize();
}

void cardTitle(const char* title, bool* on) {
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().muted);
    ImGui::TextUnformatted(title);
    ImGui::PopStyleColor();
    if (on) {
        const float btn = ImGui::CalcTextSize("Off").x + ImGui::GetStyle().FramePadding.x * 2.f + 8.f;
        if (ImGui::GetContentRegionAvail().x < btn + 8.f)
            ImGui::NewLine();
        else
            ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - btn);
        onOff("##on", on);
    }
}

void endCard() {
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
}

ImVec2 cardScreen() { return g_cardScreen; }
ImVec2 cardSize() { return g_cardSize; }

namespace {
template <typename T>
bool paramKnobT(T& m, int index, float size) {
    int n = 0;
    const ParamInfo* t = m.paramTable(n);
    if (!t || index < 0 || index >= n) return false;
    const ParamInfo& p = t[index];
    float v = m.param(index);
    char fmt[32];
    formatValue(fmt, 32, p, v);
    const bool logScale = p.curve == ParamCurve::Log;
    ImGui::PushID((p.id && p.id[0]) ? p.id : p.name);
    ImGui::BeginGroup();
    const bool ch = knob(p.name, &v, p.min, p.max, "%.3f", logScale, size);
    if (ch) m.setParam(index, v);
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::Text("%s  %s", p.name, fmt);
        ImGui::Text("%.3g – %.3g %s", static_cast<double>(p.min), static_cast<double>(p.max),
                    p.unit ? p.unit : "");
        ImGui::TextUnformatted("Double-click resets to default");
        ImGui::EndTooltip();
        if (ImGui::IsMouseDoubleClicked(0)) {
            m.setParam(index, p.defaultValue);
            ImGui::EndGroup();
            ImGui::PopID();
            return true;
        }
    }
    ImGui::EndGroup();
    ImGui::PopID();
    return ch;
}
}  // namespace

bool paramKnob(Module& m, int index, float size) { return paramKnobT(m, index, size); }
bool paramKnob(Effect& e, int index, float size) { return paramKnobT(e, index, size); }

void flowArrow(ImDrawList* dl, ImVec2 from, ImVec2 to, ImU32 col, bool dashed) {
    const float dx = to.x - from.x;
    ImVec2 c1(from.x + dx * 0.45f, from.y);
    ImVec2 c2(to.x - dx * 0.45f, to.y);
    if (dashed) {
        const int segs = 18;
        ImVec2 prev = from;
        for (int i = 1; i <= segs; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(segs);
            const float u = 1.f - t;
            ImVec2 p = ImVec2(u * u * u * from.x + 3 * u * u * t * c1.x + 3 * u * t * t * c2.x + t * t * t * to.x,
                              u * u * u * from.y + 3 * u * u * t * c1.y + 3 * u * t * t * c2.y + t * t * t * to.y);
            if (i & 1) dl->AddLine(prev, p, col, 1.8f);
            prev = p;
        }
    } else {
        dl->AddBezierCubic(from, c1, c2, to, col, 2.0f);
    }
    ImVec2 dir = ImVec2(to.x - c2.x, to.y - c2.y);
    const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y) + 1e-4f;
    dir.x /= len;
    dir.y /= len;
    const ImVec2 n(-dir.y, dir.x);
    dl->AddTriangleFilled(to, ImVec2(to.x - dir.x * 8.f + n.x * 4.f, to.y - dir.y * 8.f + n.y * 4.f),
                          ImVec2(to.x - dir.x * 8.f - n.x * 4.f, to.y - dir.y * 8.f - n.y * 4.f), col);
}

}  // namespace synth::ui
