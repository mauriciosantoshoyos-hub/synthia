// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/widgets.h"

#include "core/param_text.h"
#include "gui/icons.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace synth::ui {
namespace {

constexpr float kKnobStart = 0.75f * 3.14159265f;  // the lower left
constexpr float kKnobSweep = 1.5f * 3.14159265f;

ImVec2 onCircle(ImVec2 c, float r, float angle) { return ImVec2(c.x + r * std::cos(angle), c.y + r * std::sin(angle)); }

void arc(ImDrawList* dl, ImVec2 c, float r, float from, float to, ImU32 color, float thickness) {
    if (std::fabs(to - from) < 0.01f) return;
    dl->PathArcTo(c, r, std::min(from, to), std::max(from, to), 32);
    dl->PathStroke(color, 0, thickness);
}

/// Turn mouse movement into a new value. The raw position lives in ImGui's storage while dragging,
/// so slow drags also move parameters that only take whole steps.
void turn(const Style& s, const Value& v, ImGuiID id, float travel, bool uprightOnly = false) {
    ImGuiStorage* store = ImGui::GetStateStorage();
    if (ImGui::IsItemActivated()) store->SetFloat(id, paramToKnob(v.info, v.value));
    if (!ImGui::IsItemActive()) return;
    const ImVec2 d = ImGui::GetIO().MouseDelta;
    if (d.x == 0.f && d.y == 0.f) return;
    const float fine = ImGui::GetIO().KeyShift ? 0.1f : 1.f;
    const float raw = clampf(store->GetFloat(id) + ((uprightOnly ? 0.f : d.x) - d.y) * fine / (travel * s.px), 0.f, 1.f);
    store->SetFloat(id, raw);
    v.set(knobToParam(v.info, raw));
}

/// Double-click, right-click and the tooltip: the same for every control that holds a value.
void valueActions(const Style& s, const Value& v, const std::string& shown) {
    ImGuiStorage* store = ImGui::GetStateStorage();
    const ImGuiID id = ImGui::GetItemID();
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
        v.set(v.info.defaultValue);
        store->SetFloat(id, paramToKnob(v.info, v.info.defaultValue));
    }
    if (ImGui::IsItemActive()) {
        ImGui::SetTooltip("%s", shown.c_str());
    } else {
        hint(std::string(v.info.name) + ": " + shown + "\n" + paramText(v.info, v.info.min) + " to " +
             paramText(v.info, v.info.max) +
             "\n\nDrag to change, Shift for fine steps\nDouble-click: back to " +
             paramText(v.info, v.info.defaultValue) + "\nRight-click: type a value");
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) ImGui::OpenPopup("type");
    if (ImGui::BeginPopup("type")) {
        char text[32]{};
        ImGui::TextUnformatted(v.info.name);
        ImGui::SetNextItemWidth(8 * s.px);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const std::string now = paramText(v.info, v.value);
        if (ImGui::InputTextWithHint("##value", now.c_str(), text, sizeof text, ImGuiInputTextFlags_EnterReturnsTrue)) {
            if (const auto typed = parseParamText(v.info, text, v.value)) v.set(*typed);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

/// Let a control that holds a value be assigned. Call it after valueActions(), whose tooltip it replaces.
/// The names of things, which mapping mode and the help both need. Outside of them, nothing has to be looked up.
const ControlTargets* targetsOf(const Style& s) { return s.mapping ? &s.mapping->controllers.targets() : s.help ? &s.help->targets : nullptr; }

void mappable(const Style& s, const Value& v, ImVec2 min, ImVec2 max) {
    const ControlTargets* targets = targetsOf(s);
    if (targets) ui::mappable(s, v.owner ? targets->idOf(v.owner, v.index) : v.target, min, max);
}

void drawKnob(const Style& s, ImVec2 c, float r, const Value& v, bool hot, bool enabled) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Theme& t = s.theme;
    const float at = kKnobStart + kKnobSweep * paramToKnob(v.info, v.value);
    // A control that goes both ways lights up from its center.
    const bool twoSided = v.info.min < 0.f && v.info.max > 0.f;
    const float zero = kKnobStart + kKnobSweep * (twoSided ? paramToKnob(v.info, 0.f) : 0.f);
    const float line = std::max(1.5f, r * 0.17f);
    const ImU32 lit = packColor(enabled ? t.accent : t.muted);
    dl->AddCircleFilled(c, r * 0.74f, packColor(hot ? t.controlHover : t.knobFace), 32);
    arc(dl, c, r - line * 0.5f, kKnobStart, kKnobStart + kKnobSweep, packColor(t.knobTrack), line);
    arc(dl, c, r - line * 0.5f, zero, at, lit, line);
    dl->AddLine(onCircle(c, r * 0.28f, at), onCircle(c, r * 0.66f, at), packColor(t.text), std::max(1.5f, r * 0.13f));
}

}  // namespace

void hint(const std::string& text) {
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) return;
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(24.f * ImGui::GetFontSize());
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

void mappable(const Style& s, const std::string& target) {
    if (targetsOf(s)) mappable(s, target, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
}

void mappable(const Style& s, const ParamOwner& owner, int index) {
    if (const ControlTargets* targets = targetsOf(s)) mappable(s, targets->idOf(&owner, index));
}

void explain(const Style& s, const std::string& topic) {
    if (s.help) explain(s, topic, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
}

void explain(const Style& s, const std::string& topic, ImVec2 a, ImVec2 b) {
    if (!s.help || topic.empty()) return;
    Help& h = *s.help;
    if (topic == h.chosen) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRect(a, b, packColor(s.theme.modulation), 0.3f * s.px, 0, std::max(1.5f, 0.14f * s.px));
    }
    if (topic == h.reveal) {
        ImGui::ScrollToRect(ImGui::GetCurrentWindow(), ImRect(a, b));
        h.reveal.clear();
    }
    const float area = (b.x - a.x) * (b.y - a.y);
    if (area >= h.area || !ImGui::IsWindowHovered() || !ImGui::IsMouseHoveringRect(a, b)) return;
    h.hovered = topic;
    h.area = area;
    h.from = a;
    h.to = b;
    h.clipFrom = ImGui::GetWindowDrawList()->GetClipRectMin();
    h.clipTo = ImGui::GetWindowDrawList()->GetClipRectMax();
}

void explainWindow(const Style& s, const std::string& topic) {
    const ImVec2 a = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    explain(s, topic, a, ImVec2(a.x + size.x, a.y + size.y));
}

void mappable(const Style& s, const std::string& exact, ImVec2 a, ImVec2 b) {
    explain(s, exact, a, b);
    if (!s.mapping || exact.empty()) return;
    Mapping& m = *s.mapping;
    const std::string following = ControlTargets::followingSelection(exact);
    const std::string id = m.followSelection ? following : exact;
    const Target* target = m.controllers.targets().find(id);
    if (!target) return;
    // The control may be assigned as this track's or as the selected track's.
    std::string assigned = m.controllers.controlsFor(exact);
    if (following != exact && ControlTargets::forTrack(following, m.selectedTrack) == exact) {
        const std::string other = m.controllers.controlsFor(following);
        assigned += (assigned.empty() || other.empty() ? "" : ", ") + other;
    }
    const bool hot = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(a, b);
    const bool chosen = m.chosen == exact || m.chosen == following;
    const Theme& t = s.theme;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float round = 0.25f * s.px, line = std::max(1.f, 0.08f * s.px);
    if (chosen) {
        dl->AddRectFilled(a, b, packColor(t.accent, 0.35f), round);
        dl->AddRect(a, b, packColor(t.accent), round, 0, 2.5f * line);
    } else {
        dl->AddRectFilled(a, b, packColor(t.modulation, hot ? 0.3f : assigned.empty() ? 0.06f : 0.18f), round);
        dl->AddRect(a, b, packColor(assigned.empty() && !hot ? t.muted : t.modulation, assigned.empty() && !hot ? 0.6f : 1.f), round, 0, line);
    }
    const float pad = 0.25f * s.px, width = s.small->CalcTextSizeA(s.small->FontSize, FLT_MAX, 0.f, assigned.c_str()).x + 2 * pad;
    if (!assigned.empty() && (width > b.x - a.x + 1.f || b.y - a.y < 2.f * s.px)) {
        // The name would cover the control's own label. A dot says that it has one, and the tooltip which.
        const ImVec2 c(b.x - 0.3f * s.px, a.y + 0.3f * s.px);
        dl->AddCircleFilled(c, 0.3f * s.px, packColor(t.graph));
        dl->AddCircleFilled(c, 0.22f * s.px, packColor(t.modulation));
    } else if (!assigned.empty()) {
        dl->AddRectFilled(a, ImVec2(a.x + width, a.y + s.small->FontSize * 1.1f), packColor(t.graph), round);
        dl->AddRect(a, ImVec2(a.x + width, a.y + s.small->FontSize * 1.1f), packColor(t.modulation), round, 0, line);
        textAt(s.small, ImVec2(a.x + pad, a.y), width - 2 * pad + 1.f, 0.f, packColor(t.text), assigned);
    }
    if (!hot) return;
    ImGui::SetTooltip("%s\n%s", target->name.c_str(),
                      assigned.empty() ? "Not assigned. Click, then use a control on your controller."
                                       : ("Assigned to " + assigned + ". Click to change it.").c_str());
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) m.clicked = id;
}

void textAt(ImFont* font, ImVec2 pos, float maxWidth, float align, ImU32 color, const std::string& full) {
    const auto width = [&](const std::string& t) {
        return font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.f, t.c_str(), t.c_str() + t.size()).x;
    };
    std::string text = full;
    while (!text.empty() && width(text) > maxWidth + 0.5f) {
        const auto keep = [](char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; };
        std::string cut = text;
        if (cut.size() >= 3 && cut.compare(cut.size() - 3, 3, "…") == 0) cut.resize(cut.size() - 3);
        while (!cut.empty() && keep(cut.back())) cut.pop_back();
        if (!cut.empty()) cut.pop_back();
        text = cut.empty() ? cut : cut + "…";
    }
    const ImVec2 at(std::floor(pos.x + (maxWidth - width(text)) * align), std::floor(pos.y));
    ImGui::GetWindowDrawList()->AddText(font, font->FontSize, at, color, text.c_str());
}

void flow(float nextWidth, float gap) {
    const float space = gap < 0.f ? ImGui::GetStyle().ItemSpacing.x : gap;
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if (ImGui::GetItemRectMax().x + space + nextWidth <= right + 0.5f) ImGui::SameLine(0, space);
}

namespace {
float iconSize() { return 0.95f * ImGui::GetFontSize(); }
/// What a sign and the space behind it take up in front of a label.
float iconSpace() { return iconSize() + 0.4f * ImGui::GetFontSize(); }

/// A button that draws its sign too. The label always makes the button's ID, even where it isn't shown.
bool signedButton(const char* label, Icon icon, bool withText, ImVec2 size) {
    const float pad = ImGui::GetStyle().FramePadding.x, text = ImGui::CalcTextSize(label, nullptr, true).x;
    if (size.x <= 0.f) size.x = withText ? text + iconSpace() + 2 * pad : signWidth();
    const float room = size.x - 2 * pad;
    withText = withText && room >= text + iconSpace() - 0.5f;
    const ImU32 ink = ImGui::GetColorU32(ImGuiCol_Text);
    // The sign and the text are centered together, so the text alone is right of the middle.
    const float align = withText && room > text ? std::min(1.f, 0.5f + 0.5f * iconSpace() / (room - text)) : 0.5f;
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(align, 0.5f));
    if (!withText) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0, 0, 0, 0));
    const bool hit = ImGui::Button(label, size);
    if (!withText) ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float x = withText ? a.x + 0.5f * (size.x - text - iconSpace() + iconSize()) : 0.5f * (a.x + b.x);
    drawIcon(ImGui::GetWindowDrawList(), icon, ImVec2(x, 0.5f * (a.y + b.y)), iconSize(), ink);
    return hit;
}

/// Give what `draw` draws the colors of something that is on.
template <typename Fn>
bool lit(bool on, ImVec4 color, ImVec4 ink, Fn draw) {
    if (on) {
        ImGui::PushStyleColor(ImGuiCol_Button, color);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, color);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, color);
        ImGui::PushStyleColor(ImGuiCol_Text, ink);
    }
    const bool hit = draw();
    if (on) ImGui::PopStyleColor(4);
    return hit;
}
}  // namespace

float buttonWidth(const char* label) {
    return ImGui::CalcTextSize(label, nullptr, true).x + 2 * ImGui::GetStyle().FramePadding.x + (iconFor(label) == Icon::None ? 0.f : iconSpace());
}

float signWidth() { return iconSize() + 2 * ImGui::GetStyle().FramePadding.x; }

bool signButton(const Style& s, const char* label, bool active) {
    return lit(active, s.theme.accent, s.theme.onAccent, [&] { return signedButton(label, iconFor(label), false, ImVec2(0, 0)); });
}

float toolWidth(const Style& s, const char* label) {
    return std::max(3.4f * s.px, s.small->CalcTextSizeA(s.small->FontSize, FLT_MAX, 0.f, label).x + 0.8f * s.px);
}

bool toolButton(const Style& s, const char* label, bool active) {
    return lit(active, s.theme.accent, s.theme.onAccent, [&] {
        const ImVec2 size(toolWidth(s, label), 2.9f * s.px);
        const ImU32 ink = ImGui::GetColorU32(ImGuiCol_Text);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0, 0, 0, 0));
        const bool hit = ImGui::Button(label, size);
        ImGui::PopStyleColor();
        const ImVec2 a = ImGui::GetItemRectMin();
        drawIcon(ImGui::GetWindowDrawList(), iconFor(label), ImVec2(a.x + 0.5f * size.x, a.y + 1.05f * s.px), 1.25f * s.px, ink);
        textAt(s.small, ImVec2(a.x, a.y + size.y - s.small->FontSize - 0.2f * s.px), size.x, 0.5f, ink, label);
        return hit;
    });
}

bool button(const Style& s, const char* label, bool active, ImVec2 size) {
    return litButton(s, label, active, s.theme.accent, s.theme.onAccent, size);
}

bool litButton(const Style&, const char* label, bool on, ImVec4 color, ImVec4 ink, ImVec2 size) {
    const Icon icon = iconFor(label);
    return lit(on, color, ink, [&] { return icon == Icon::None ? ImGui::Button(label, size) : signedButton(label, icon, true, size); });
}

bool toggle(const Style& s, const char* id, bool on) {
    const ImVec2 size = s.size(2.7f, 1.45f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool hit = ImGui::InvisibleButton(id, size);
    const Theme& t = s.theme;
    const bool hot = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q(p.x + size.x, p.y + size.y);
    dl->AddRectFilled(p, q, packColor(on ? t.accent : (hot ? t.controlHover : t.control)), size.y * 0.5f);
    if (!on || hot) dl->AddRect(p, q, packColor(on ? t.text : t.muted, 0.6f), size.y * 0.5f, 0, std::max(1.f, 0.06f * s.px));
    textAt(s.small, ImVec2(p.x, p.y + (size.y - s.small->FontSize) * 0.5f), size.x, 0.5f,
           packColor(on ? t.onAccent : t.text), on ? "On" : "Off");
    return hit;
}

void toggle(const Style& s, ParamOwner& owner, int index) {
    if (toggle(s, owner.paramInfo(index).id, owner.flag(index))) owner.setParam(index, owner.flag(index) ? 0.f : 1.f);
    mappable(s, owner, index);
}

void choices(const Style& s, ParamOwner& owner, int index) {
    const ParamInfo& p = owner.paramInfo(index);
    const float gap = 0.25f * s.px;
    ImVec2 a(FLT_MAX, FLT_MAX), b(-FLT_MAX, -FLT_MAX);
    ImGui::PushID(p.id);
    for (int i = 0; i < p.choiceCount; ++i) {
        const float value = p.min + p.step * static_cast<float>(i);
        if (i) flow(buttonWidth(p.choices[i]), gap);
        if (button(s, p.choices[i], owner.param(index) == value, ImVec2(0, em::kRow * s.px))) owner.setParam(index, value);
        const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        a = ImVec2(std::min(a.x, min.x), std::min(a.y, min.y));
        b = ImVec2(std::max(b.x, max.x), std::max(b.y, max.y));
    }
    ImGui::PopID();
    if (const ControlTargets* targets = targetsOf(s)) mappable(s, targets->idOf(&owner, index), a, b);
}

void choiceMenu(const Style& s, const char* label, ParamOwner& owner, int index, float width) {
    const ParamInfo& p = owner.paramInfo(index);
    ImGui::PushID(p.id);
    ImGui::BeginGroup();
    if (*label) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", label);
        ImGui::SameLine(0, 0.35f * s.px);
    }
    ImGui::SetNextItemWidth(width * s.px);
    if (ImGui::BeginCombo("##menu", paramText(p, owner.param(index)).c_str(), ImGuiComboFlags_HeightLarge)) {
        for (int i = 0; i < p.choiceCount; ++i) {
            const float value = p.min + p.step * static_cast<float>(i);
            if (ImGui::Selectable(p.choices[i], owner.param(index) == value)) owner.setParam(index, value);
        }
        ImGui::EndCombo();
    }
    ImGui::EndGroup();
    ImGui::PopID();
    mappable(s, owner, index);
}

int pick(const char* id, std::span<const std::string> items, int current, float widthPx) {
    int picked = -1;
    ImGui::SetNextItemWidth(widthPx);
    const bool known = current >= 0 && current < static_cast<int>(items.size());
    if (ImGui::BeginCombo(id, known ? items[static_cast<std::size_t>(current)].c_str() : "", ImGuiComboFlags_HeightLarge)) {
        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            ImGui::PushID(i);
            if (ImGui::Selectable(items[static_cast<std::size_t>(i)].c_str(), i == current)) picked = i;
            if (i == current && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY(0.5f);
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    return picked;
}

Value valueOf(ParamOwner& owner, int index) {
    return {owner.paramInfo(index), owner.param(index), [&owner, index](float v) { owner.setParam(index, v); }, {}, &owner, index};
}

void knob(const Style& s, const Value& v, const std::string& text) {
    const ImVec2 cell = s.size(em::kKnobW, em::kKnobH);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool enabled = text.empty();
    ImGui::PushID(v.info.id);
    ImGui::InvisibleButton("knob", cell);
    turn(s, v, ImGui::GetItemID(), 9.f);
    const std::string shown = enabled ? paramText(v.info, v.value) : text;
    const float r = 1.35f * s.px;
    drawKnob(s, ImVec2(p.x + cell.x * 0.5f, p.y + r), r, v, ImGui::IsItemHovered() || ImGui::IsItemActive(), enabled);
    textAt(ImGui::GetFont(), ImVec2(p.x, p.y + 2.75f * s.px), cell.x, 0.5f, packColor(s.theme.text), shown);
    textAt(s.small, ImVec2(p.x, p.y + 4.05f * s.px), cell.x, 0.5f, packColor(s.theme.muted), v.info.name);
    valueActions(s, v, shown);
    mappable(s, v, p, ImVec2(p.x + cell.x, p.y + cell.y));
    ImGui::PopID();
}

void knob(const Style& s, ParamOwner& owner, int index) { knob(s, valueOf(owner, index)); }

void knobs(const Style& s, ParamOwner& owner, std::initializer_list<int> indexes) {
    bool first = true;
    for (const int i : indexes) {
        if (!first) flow(em::kKnobW * s.px, 0.f);
        first = false;
        knob(s, owner, i);
    }
}

void miniKnob(const Style& s, const Value& v) {
    const float d = 1.6f * s.px;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(v.info.id);
    ImGui::InvisibleButton("knob", ImVec2(d, d));
    turn(s, v, ImGui::GetItemID(), 9.f);
    drawKnob(s, ImVec2(p.x + d * 0.5f, p.y + d * 0.5f), d * 0.5f, v, ImGui::IsItemHovered() || ImGui::IsItemActive(), true);
    valueActions(s, v, paramText(v.info, v.value));
    mappable(s, v, p, ImVec2(p.x + d, p.y + d));
    ImGui::PopID();
}

void slider(const Style& s, const Value& v, float width, const std::string& text, float level) {
    const ImVec2 size(width, 1.6f * s.px);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const Theme& t = s.theme;
    ImGui::PushID(v.info.id);
    ImGui::InvisibleButton("slider", size);
    turn(s, v, ImGui::GetItemID(), size.x / s.px);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float round = 0.3f * s.px;
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), packColor(hot ? t.controlHover : t.control), round);
    const float x = p.x + size.x * paramToKnob(v.info, v.value), line = std::max(2.f, 0.14f * s.px);
    if (x - p.x > round) dl->AddRectFilled(p, ImVec2(x, p.y + size.y), packColor(t.accent, 0.3f), round);
    if (level > 0.f)
        dl->AddRectFilled(ImVec2(p.x, p.y + size.y * 0.84f), ImVec2(p.x + size.x * std::min(level, 1.f), p.y + size.y),
                          packColor(t.modulation), round, ImDrawFlags_RoundCornersBottom);
    const float edge = std::clamp(x - line * 0.5f, p.x, p.x + size.x - line);
    // Two notches mark the position. A line all the way down would cut through the text.
    const float notch = std::max(2.f, (size.y - s.small->FontSize) * 0.42f);
    dl->AddRectFilled(ImVec2(edge, p.y), ImVec2(edge + line, p.y + notch), packColor(t.accent));
    dl->AddRectFilled(ImVec2(edge, p.y + size.y - notch), ImVec2(edge + line, p.y + size.y), packColor(t.accent));
    textAt(s.small, ImVec2(p.x + 0.5f * s.px, p.y + (size.y - s.small->FontSize) * 0.5f), size.x - s.px, 0.f,
           packColor(t.text), text);
    valueActions(s, v, text);
    mappable(s, v, p, ImVec2(p.x + size.x, p.y + size.y));
    ImGui::PopID();
}

void fader(const Style& s, const Value& v, ImVec2 size, const std::string& text, float level) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const Theme& t = s.theme;
    const float meterW = 0.4f * s.px, gap = 0.2f * s.px, trackW = size.x - meterW - gap;
    const float cap = 0.9f * s.px, travel = size.y - cap;
    ImGui::PushID(v.info.id);
    ImGui::InvisibleButton("fader", size);
    turn(s, v, ImGui::GetItemID(), travel / s.px, true);
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float slot = std::max(2.f, 0.22f * s.px), middle = p.x + trackW * 0.5f, round = 0.2f * s.px;
    const auto heightOf = [&](float value) { return p.y + cap * 0.5f + travel * (1.f - paramToKnob(v.info, value)); };
    dl->AddRectFilled(ImVec2(middle - slot * 0.5f, p.y), ImVec2(middle + slot * 0.5f, p.y + size.y), packColor(t.knobTrack), slot * 0.5f);
    // A tick marks the value that a double-click goes back to.
    const float rest = heightOf(v.info.defaultValue);
    dl->AddLine(ImVec2(p.x, rest), ImVec2(p.x + trackW, rest), packColor(t.muted, 0.7f), std::max(1.f, 0.06f * s.px));
    const float y = heightOf(v.value);
    dl->AddRectFilled(ImVec2(middle - slot * 0.5f, y), ImVec2(middle + slot * 0.5f, p.y + size.y), packColor(t.accent, 0.6f), slot * 0.5f);
    dl->AddRectFilled(ImVec2(p.x, y - cap * 0.5f), ImVec2(p.x + trackW, y + cap * 0.5f), packColor(hot ? t.controlHover : t.knobFace), round);
    dl->AddRect(ImVec2(p.x, y - cap * 0.5f), ImVec2(p.x + trackW, y + cap * 0.5f), packColor(t.muted), round);
    dl->AddLine(ImVec2(p.x + round, y), ImVec2(p.x + trackW - round, y), packColor(t.accent), std::max(2.f, 0.14f * s.px));
    const ImVec2 m(p.x + trackW + gap, p.y);
    dl->AddRectFilled(m, ImVec2(m.x + meterW, m.y + size.y), packColor(t.graph), 0.1f * s.px);
    if (level > 0.f)
        dl->AddRectFilled(ImVec2(m.x, m.y + size.y * (1.f - std::min(level, 1.f))), ImVec2(m.x + meterW, m.y + size.y),
                          packColor(t.modulation), 0.1f * s.px);
    valueActions(s, v, text);
    mappable(s, v, p, ImVec2(p.x + size.x, p.y + size.y));
    ImGui::PopID();
}

void beginCard(const Style& s, const char* id, ImVec2 origin, const Box& b, CardKind kind, const char* title, bool on, int copies) {
    const CardColors& c = s.theme.card(kind);
    ImGui::SetCursorScreenPos(ImVec2(origin.x + b.x, origin.y + b.y));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.fill);
    ImGui::PushStyleColor(ImGuiCol_Border, c.border);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, s.size(em::kPad, em::kPad));
    // Cards never scroll by themselves, so the wheel always moves the page.
    ImGui::BeginChild(id, ImVec2(b.w, b.h), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, s.size(em::kGap, em::kGap));
    ImGui::PushFont(s.bold);
    ImGui::PushStyleColor(ImGuiCol_Text, on ? c.title : s.theme.muted);
    ImGui::BeginGroup();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (em::kRow * s.px - s.bold->FontSize) * 0.5f);
    ImGui::TextUnformatted(title);
    ImGui::EndGroup();
    const ImVec2 end = ImGui::GetItemRectMax();
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::SameLine(0, 0);
    const float badgeW = copies > 1 ? 0.45f * s.px + badgeWidth(s, copies) : 0.f;
    const float rowY = ImGui::GetCursorScreenPos().y;
    ImGui::Dummy(ImVec2(badgeW, em::kRow * s.px));  // every title row has the same height
    badge(s, ImVec2(end.x + 0.45f * s.px, rowY + 0.3f * s.px), copies, on ? c.title : s.theme.muted);
}

bool textField(const char* id, const char* empty, std::string& text, float width, std::size_t most) {
    std::array<char, 1024> buf{};
    most = std::min(most, buf.size() - 1);
    text.copy(buf.data(), most);
    ImGui::SetNextItemWidth(width);
    if (!ImGui::InputTextWithHint(id, empty, buf.data(), most + 1)) return false;
    text = buf.data();
    return true;
}

float badgeWidth(const Style& s, int copies) {
    return copies > 1 ? s.small->CalcTextSizeA(s.small->FontSize, FLT_MAX, 0.f, "×8").x + 0.6f * s.px : 0.f;
}

void badge(const Style& s, ImVec2 at, int copies, ImVec4 color) {
    if (copies <= 1) return;
    const ImVec2 to(at.x + badgeWidth(s, copies), at.y + 1.1f * s.px);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(at, to, packColor(color), 0.55f * s.px);
    textAt(s.small, ImVec2(at.x, at.y + (1.1f * s.px - s.small->FontSize) * 0.5f), to.x - at.x, 0.5f,
           packColor(s.theme.graph), "×" + std::to_string(copies));
    if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(at, to))
        ImGui::SetTooltip("There are %d of these, one for each note.\nThe settings work on all of them.", copies);
}

void endCard() {
    ImGui::PopStyleVar();
    ImGui::EndChild();
}

void titleRight(float width) {
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.f, ImGui::GetContentRegionAvail().x - width));
}

float remainingHeight(const Style& s, int rows, float rowHeight) {
    return std::max(1.5f * s.px,
                    ImGui::GetContentRegionAvail().y - static_cast<float>(rows) * (rowHeight + em::kGap) * s.px);
}

Box graphFrame(const Style& s, ImVec2 size, std::span<const float> vertical, float horizontal) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 grid = packColor(s.theme.graphGrid);
    const float line = std::max(1.f, std::floor(0.06f * s.px));
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), packColor(s.theme.graph), 0.3f * s.px);
    if (horizontal >= 0.f)
        dl->AddLine(ImVec2(p.x, p.y + size.y * horizontal), ImVec2(p.x + size.x, p.y + size.y * horizontal), grid, line);
    for (const float x : vertical)
        dl->AddLine(ImVec2(p.x + size.x * x, p.y), ImVec2(p.x + size.x * x, p.y + size.y), grid, line);
    const float pad = 0.15f * s.px;
    return {p.x + pad, p.y + pad, size.x - 2 * pad, size.y - 2 * pad};
}

void drawCurve(const Style& s, const Box& a, const Curve& c) {
    if (c.y.size() < 2) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const auto place = [&](float v) { return a.y + a.h * (1.f - clampf((v - c.low) / (c.high - c.low), 0.f, 1.f)); };
    std::vector<ImVec2> points;
    points.reserve(c.y.size());
    const float dx = a.w / static_cast<float>(c.y.size() - 1);
    for (std::size_t i = 0; i < c.y.size(); ++i) points.emplace_back(a.x + dx * static_cast<float>(i), place(c.y[i]));
    if (c.fillFrom < 1e9f) {
        const float base = place(c.fillFrom);
        const ImU32 shade = packColor(c.color, 0.18f);
        // Smoothed edges would show as stripes where the strips meet.
        const ImDrawListFlags flags = dl->Flags;
        dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
        for (std::size_t i = 1; i < points.size(); ++i)
            dl->AddQuadFilled(points[i - 1], points[i], ImVec2(points[i].x, base), ImVec2(points[i - 1].x, base), shade);
        dl->Flags = flags;
    }
    dl->AddPolyline(points.data(), static_cast<int>(points.size()), packColor(c.color), 0, std::max(1.5f, 0.11f * s.px));
}

void drawBars(const Style& s, const Box& a, std::span<const float> heights, ImVec4 color) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float step = a.w / static_cast<float>(std::max<std::size_t>(1, heights.size()));
    for (std::size_t i = 0; i < heights.size(); ++i) {
        const float h = a.h * clampf(heights[i], 0.f, 1.f);
        if (h < 0.5f) continue;
        const float x = a.x + step * static_cast<float>(i);
        dl->AddRectFilled(ImVec2(x, a.y + a.h - h), ImVec2(x + std::max(1.f, step - 0.12f * s.px), a.y + a.h),
                          packColor(color, 0.85f));
    }
}

bool dragHandle(const Style& s, const char* id, const Box& a, ImVec2* at, const char* label, bool active) {
    const ImVec2 c(a.x + a.w * clampf(at->x, 0.f, 1.f), a.y + a.h * (1.f - clampf(at->y, 0.f, 1.f)));
    const float r = 0.55f * s.px, reach = 0.85f * s.px;
    const ImVec2 back = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(c.x - reach, c.y - reach));
    ImGui::InvisibleButton(id, ImVec2(2 * reach, 2 * reach));
    const bool moving = ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 1.f);
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddCircleFilled(c, hot ? r * 1.2f : r, packColor(active ? s.theme.accent : s.theme.controlHover), 24);
    if (label[0])
        textAt(s.small, ImVec2(c.x - reach, c.y - s.small->FontSize * 0.5f), 2 * reach, 0.5f,
               packColor(active ? s.theme.onAccent : s.theme.text), label);
    ImGui::SetCursorScreenPos(back);
    if (!moving) return false;
    const ImVec2 m = ImGui::GetMousePos();
    *at = ImVec2(clampf((m.x - a.x) / a.w, 0.f, 1.f), clampf(1.f - (m.y - a.y) / a.h, 0.f, 1.f));
    return true;
}

void arrow(const Style& s, std::span<const ImVec2> points, bool dashed) {
    if (points.size() < 2) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 color = packColor(dashed ? s.theme.modulation : s.theme.signal);
    const float line = std::max(1.5f, 0.11f * s.px), head = 0.5f * s.px;
    const ImVec2 tip = points.back(), before = points[points.size() - 2];
    const float dx = tip.x - before.x, dy = tip.y - before.y;
    const float len = std::max(1.f, std::sqrt(dx * dx + dy * dy));
    const ImVec2 dir(dx / len, dy / len), side(-dir.y, dir.x);
    const ImVec2 neck(tip.x - dir.x * head, tip.y - dir.y * head);
    for (std::size_t i = 1; i < points.size(); ++i) {
        const ImVec2 a = points[i - 1], b = i + 1 == points.size() ? neck : points[i];
        if (!dashed) {
            dl->AddLine(a, b, color, line);
            continue;
        }
        const float length = std::hypot(b.x - a.x, b.y - a.y), dash = 0.35f * s.px;
        for (float d = 0; d < length; d += 2 * dash) {
            const float u = d / length, w = std::min(length, d + dash) / length;
            dl->AddLine(ImVec2(lerp(a.x, b.x, u), lerp(a.y, b.y, u)), ImVec2(lerp(a.x, b.x, w), lerp(a.y, b.y, w)), color, line);
        }
    }
    const float half = head * 0.55f;
    dl->AddTriangleFilled(tip, ImVec2(neck.x + side.x * half, neck.y + side.y * half),
                          ImVec2(neck.x - side.x * half, neck.y - side.y * half), color);
}

}  // namespace synth::ui
