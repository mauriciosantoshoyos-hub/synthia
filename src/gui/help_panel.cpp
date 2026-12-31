// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/help_panel.h"

#include "core/param_text.h"
#include "gui/help_text.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace synth::ui {
namespace {

/// A box in the picture. Across, it is measured in parts of the width, and down in ems.
struct Part {
    const char* topic;
    const char* label;
    float x, y, w;
    CardKind kind;
    const char* brief = nullptr;  // the label where there is little room
};
constexpr float kPartH = 1.7f;
constexpr float kNoteTop = 6.f, kNoteBottom = 19.f;     // the frame around what every note has for itself
constexpr float kAllTop = 26.4f, kAllBottom = 30.4f;    // the frame around what all tracks share
constexpr float kPictureH = 40.1f;

constexpr auto kParts = std::to_array<Part>({
    {"piano", "Keys", 0.f, 0.f, 0.3f, CardKind::Note},
    {"seq", "Sequencer", 0.35f, 0.f, 0.3f, CardKind::Note},
    {"loop", "Loop", 0.7f, 0.f, 0.3f, CardKind::Note},
    {"arp", "Arpeggiator", 0.2f, 3.1f, 0.34f, CardKind::Note},
    {"noise", "Noise", 0.03f, 7.7f, 0.32f, CardKind::Source},
    {"osc", "Oscillator", 0.38f, 7.7f, 0.32f, CardKind::Source},
    {"mix", "Mixer", 0.2f, 10.7f, 0.34f, CardKind::Level},
    {"filters.lp", "Low-pass", 0.03f, 13.7f, 0.21f, CardKind::Filter, "Low"},
    {"filters.hp", "High-pass", 0.26f, 13.7f, 0.21f, CardKind::Filter, "High"},
    {"filters.bp", "Band-pass", 0.49f, 13.7f, 0.21f, CardKind::Filter, "Band"},
    {"amp", "Amp", 0.26f, 16.7f, 0.21f, CardKind::Level},
    {"env", "Envelope", 0.52f, 16.7f, 0.18f, CardKind::Modulator, "Env"},
    {"lfo1", "LFO 1", 0.78f, 7.7f, 0.22f, CardKind::Modulator},
    {"lfo2", "LFO 2", 0.78f, 13.7f, 0.22f, CardKind::Modulator},
    {"chain", "Effects", 0.2f, 20.4f, 0.34f, CardKind::Effect},
    {"out", "Track output", 0.f, 23.3f, 0.34f, CardKind::Level},
    {"mixer", "Mixer", 0.03f, 28.1f, 0.28f, CardKind::Level},
    {"master", "Master", 0.37f, 28.1f, 0.26f, CardKind::Level},
    {"mix.tape", "Recorder", 0.69f, 28.1f, 0.28f, CardKind::Level},
    {"track", "Tracks", 0.f, 32.f, 0.3f, CardKind::Note},
    {"preset", "Presets", 0.35f, 32.f, 0.3f, CardKind::Note},
    {"setups", "Setups", 0.7f, 32.f, 0.3f, CardKind::Note},
    {"song", "Song", 0.f, 34.1f, 0.3f, CardKind::Note},
    {"transport", "Play, tempo", 0.35f, 34.1f, 0.3f, CardKind::Note},
    {"map", "Controllers", 0.7f, 34.1f, 0.3f, CardKind::Note},
    {"settings", "Settings", 0.f, 36.2f, 0.3f, CardKind::Note},
    {"project", "Projects", 0.35f, 36.2f, 0.3f, CardKind::Note},
    {"mic", "Microphone", 0.7f, 36.2f, 0.3f, CardKind::Note},
    {"visual", "Visualizer", 0.f, 38.3f, 0.3f, CardKind::Note},
});

struct Line {
    float x1, y1, x2, y2;
    bool dashed = false;
};
constexpr auto kLines = std::to_array<Line>({
    {0.15f, kPartH, 0.28f, 3.1f}, {0.5f, kPartH, 0.4f, 3.1f}, {0.85f, kPartH, 0.52f, 3.1f},
    {0.37f, 4.8f, 0.37f, kNoteTop},
    {0.19f, 9.4f, 0.28f, 10.7f}, {0.54f, 9.4f, 0.46f, 10.7f},
    {0.28f, 12.4f, 0.135f, 13.7f}, {0.365f, 12.4f, 0.365f, 13.7f}, {0.46f, 12.4f, 0.595f, 13.7f},
    {0.135f, 15.4f, 0.29f, 16.7f}, {0.365f, 15.4f, 0.365f, 16.7f}, {0.595f, 15.4f, 0.44f, 16.7f},
    {0.365f, 18.4f, 0.365f, 20.4f}, {0.3f, 22.1f, 0.24f, 23.3f}, {0.17f, 25.f, 0.17f, 28.1f},
    {0.31f, 28.95f, 0.37f, 28.95f}, {0.63f, 28.95f, 0.69f, 28.95f},
    {0.52f, 17.55f, 0.47f, 17.55f, true}, {0.78f, 8.55f, 0.7f, 8.55f, true}, {0.78f, 14.55f, 0.7f, 14.55f, true},
});

/// The box that stands for a topic: its own, or that of the part it belongs to.
std::string_view partOf(const HelpTopic* topic) {
    for (const HelpTopic* t = topic; t; t = helpParent(*t))
        for (const Part& p : kParts)
            if (t->id == p.topic) return t->id;
    // Single effects are in the chain. The group of filters is lit as a whole by picture().
    constexpr std::array<std::string_view, 10> kEffects{"dist", "crush", "comp", "eq", "chorus", "flanger", "phaser", "tremolo", "delay", "reverb"};
    for (const HelpTopic* t = topic; t; t = helpParent(*t)) {
        if (std::find(kEffects.begin(), kEffects.end(), t->id) != kEffects.end()) return "chain";
        if (t->id == "filters") return "filters";
        if (t->id == "size" || t->id == "status") return "settings";
    }
    return {};
}

void group(const Style& s, ImVec2 a, ImVec2 b, const std::string& title, int copies, float align = 0.f) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, packColor(s.theme.control, 0.4f), 0.4f * s.px);
    dl->AddRect(a, b, packColor(s.theme.border), 0.4f * s.px);
    const float w = s.small->CalcTextSizeA(s.small->FontSize, FLT_MAX, 0.f, title.c_str()).x;
    textAt(s.small, ImVec2(a.x + 0.5f * s.px, a.y + 0.3f * s.px), b.x - a.x - s.px, align, packColor(s.theme.muted), title);
    badge(s, ImVec2(a.x + 0.9f * s.px + w, a.y + 0.2f * s.px), copies, s.theme.muted);
}

/// Draw the picture. Returns the topic that was clicked, or nothing.
std::string picture(const Style& s, std::string_view lit, int copies) {
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const auto at = [&](float x, float y) { return ImVec2(o.x + x * width, o.y + y * s.px); };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    group(s, at(0.f, kNoteTop), at(0.73f, kNoteBottom), copies > 1 ? "Once for each note" : "One note at a time", copies);
    group(s, at(0.f, kAllTop), at(1.f, kAllBottom), "All tracks together", 1, 1.f);
    for (const Line& l : kLines) {
        const std::array<ImVec2, 2> path{at(l.x1, l.y1), at(l.x2, l.y2)};
        arrow(s, path, l.dashed);
    }
    std::string clicked;
    for (const Part& p : kParts) {
        const ImVec2 a = at(p.x, p.y), b(a.x + p.w * width, a.y + kPartH * s.px);
        ImGui::SetCursorScreenPos(a);
        if (ImGui::InvisibleButton(p.topic, ImVec2(b.x - a.x, b.y - a.y))) clicked = p.topic;
        const bool hot = ImGui::IsItemHovered();
        const bool on = lit == p.topic || (lit == "filters" && std::string_view(p.topic).starts_with("filters."));
        const CardColors& c = s.theme.card(p.kind);
        dl->AddRectFilled(a, b, packColor(on ? s.theme.accent : c.fill), 0.3f * s.px);
        dl->AddRect(a, b, packColor(on || hot ? s.theme.accent : c.border), 0.3f * s.px, 0, std::max(1.f, (hot ? 0.12f : 0.07f) * s.px));
        const bool fits = s.small->CalcTextSizeA(s.small->FontSize, FLT_MAX, 0.f, p.label).x <= b.x - a.x - 0.3f * s.px;
        textAt(s.small, ImVec2(a.x + 0.15f * s.px, a.y + (b.y - a.y - s.small->FontSize) * 0.5f), b.x - a.x - 0.3f * s.px, 0.5f,
               packColor(on ? s.theme.onAccent : c.title), fits || !p.brief ? p.label : p.brief);
    }
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(1, kPictureH * s.px));
    return clicked;
}

/// The range of a knob or slider, and where a new track has it.
std::string rangeText(const ParamInfo& p) {
    if (p.choices || (p.min == 0.f && p.max == 1.f && p.step == 1.f)) return {};
    return "From " + paramText(p, p.min) + " to " + paramText(p, p.max) + ". A new track has " + paramText(p, p.defaultValue) + ".";
}

/// Return the setting that an id stands for, or nullptr.
const ParamInfo* settingOf(Track& v, std::string_view id) {
    const ParamInfo* found = nullptr;
    v.forEachGroup([&](const char* group, ParamOwner& m) {
        for (int i = 0; i < m.paramCount(); ++i)
            if (std::string(group) + "." + m.paramInfo(i).id == id) found = &m.paramInfo(i);
    });
    return found;
}

/// The text about what was clicked. Returns another topic to go to, or nothing.
std::string explanation(const Style& s, const HelpTopic& topic, Track& v) {
    std::string next;
    ImGui::PushFont(s.bold);
    ImGui::TextWrapped("%s", std::string(topic.title).c_str());
    ImGui::PopFont();
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextUnformatted(topic.text.data(), topic.text.data() + topic.text.size());
    if (const ParamInfo* p = settingOf(v, topic.id)) {
        const std::string range = rangeText(*p);
        if (!range.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, s.theme.muted);
            ImGui::TextUnformatted(range.c_str());
            ImGui::PopStyleColor();
        }
    }
    ImGui::PopTextWrapPos();
    if (const HelpTopic* parent = helpParent(topic)) {
        if (button(s, ("Part of: " + std::string(parent->title)).c_str())) next = parent->id;
        flow(buttonWidth("Overview"));
    }
    if (topic.id != "overview" && button(s, "Overview")) next = "overview";
    return next;
}

/// Unfold the section that a topic is in, so that it can be scrolled to.
void unfold(UiPrefs& prefs, std::string_view part) {
    constexpr std::array<std::string_view, 4> kInTracks{"track", "preset", "loop", "notes.count"};
    if (std::find(kInTracks.begin(), kInTracks.end(), part) != kInTracks.end()) prefs.showTracks = true;
    else if (part == "song") prefs.showSong = true;
    else if (part == "visual") prefs.showVisualizer = true;
    else if (part == "seq" || part == "arp") prefs.showNotes = true;
    else prefs.showSound = true;
}

}  // namespace

float helpWidth(float windowWidth, float px) { return std::clamp(windowWidth * 0.32f, std::min(19.f * px, windowWidth * 0.5f), 32.f * px); }

void drawHelp(const Style& s, PanelState& state, AudioEngine& engine) {
    const HelpTopic* topic = findHelp(state.helpTopic);
    if (!topic) topic = &helpTopics().front();
    Track& v = engine.tracks().selected();
    ImGui::PushFont(s.bold);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Help");
    ImGui::PopFont();
    titleRight(buttonWidth("Done"));
    if (button(s, "Done", true)) state.help = false;
    hint("Close the help (Escape or F1).");
    ImGui::Separator();

    std::string next = explanation(s, *topic, v);
    ImGui::Separator();
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextDisabled("One track, from the notes to the speakers. Solid arrows carry notes and sound, dashed arrows move a setting.");
    ImGui::PopTextWrapPos();
    const std::string clicked = picture(s, partOf(topic), v.noteCount());
    if (!clicked.empty()) {
        next = clicked;
        unfold(state.prefs, clicked);
        state.helpReveal = clicked == "loop" ? "loop.picture" : clicked;  // a loop has no frame of its own
    }
    if (!next.empty()) state.helpTopic = next;
}

void finishHelp(const Style& s, PanelState& state, const Help& help) {
    state.helpReveal.clear();  // what isn't on the panel can't be scrolled to
    if (help.hovered.empty()) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    dl->PushClipRect(help.clipFrom, help.clipTo);
    dl->AddRect(help.from, help.to, packColor(s.theme.accent), 0.3f * s.px, 0, std::max(1.5f, 0.12f * s.px));
    dl->PopClipRect();
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) state.helpTopic = help.hovered;
}

}  // namespace synth::ui
