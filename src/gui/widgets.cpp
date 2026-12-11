// SPDX-License-Identifier: GPL-3.0-or-later
#include "widgets.h"

#include "core/dsp.h"
#include "imgui-knobs.h"

#include <cmath>
#include <cstdio>

namespace synth::ui {

bool knob(const char* label, float* value, float min, float max, const char* fmt, bool logScale) {
    if (!value) return false;
    if (logScale) {
        float t = logUnlerp(min, max, *value);
        const bool ch = ImGuiKnobs::Knob(label, &t, 0.f, 1.f, 0.f, fmt, ImGuiKnobVariant_Wiper, 48.f);
        if (ch) *value = logLerp(min, max, t);
        return ch;
    }
    return ImGuiKnobs::Knob(label, value, min, max, 0.f, fmt, ImGuiKnobVariant_Wiper, 48.f);
}

bool modeButtons(const char* id, int* current, const char* const* labels, int count) {
    bool changed = false;
    ImGui::PushID(id);
    for (int i = 0; i < count; ++i) {
        if (i) ImGui::SameLine();
        const bool sel = (*current == i);
        if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.95f, 0.62f, 0.18f, 1.f));
        if (ImGui::Button(labels[i], ImVec2(64, 24))) {
            *current = i;
            changed = true;
        }
        if (sel) ImGui::PopStyleColor();
    }
    ImGui::PopID();
    return changed;
}

void moduleCard(const char* title, ImVec4 color, ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color);
    ImGui::BeginChild(title, size, ImGuiChildFlags_Borders);
    ImGui::TextUnformatted(title);
}

bool toggle(const char* label, bool* on) {
    return ImGui::Checkbox(label, on);
}

bool paramKnob(Module& m, int index) {
    int n = 0;
    const ParamInfo* t = m.paramTable(n);
    if (!t || index < 0 || index >= n) return false;
    const ParamInfo& p = t[index];
    float v = m.param(index);
    char fmt[32];
    std::snprintf(fmt, sizeof(fmt), "%%.2f %s", p.unit);
    const bool logScale = p.curve == ParamCurve::Log;
    const bool ch = knob(p.name, &v, p.min, p.max, fmt, logScale);
    if (ch) m.setParam(index, v);
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::Text("%s  %.3g – %.3g %s", p.name, static_cast<double>(p.min), static_cast<double>(p.max),
                    p.unit);
        ImGui::TextUnformatted("Double-click resets to default");
        ImGui::EndTooltip();
        if (ImGui::IsMouseDoubleClicked(0)) {
            m.setParam(index, p.defaultValue);
            return true;
        }
    }
    return ch;
}

}  // namespace synth::ui
