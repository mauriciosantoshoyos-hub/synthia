// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/app.h"

#include "core/param_text.h"
#include "gui/cards.h"
#include "gui/fader_lanes.h"
#include "gui/help_panel.h"
#include "gui/keys.h"
#include "gui/leave.h"
#include "gui/mapping_bar.h"
#include "gui/song_panel.h"
#include "gui/mic_panel.h"
#include "gui/preset_menus.h"
#include "gui/project_panel.h"
#include "gui/sound_editor.h"
#include "gui/tape_panel.h"
#include "gui/tracks.h"
#include "gui/visualizer.h"
#include "gui/widgets.h"
#include "imgui_internal.h"  // ClosePopupToLevel: ImGui has no public way to close a menu from outside it

#include <algorithm>
#include <cmath>
#include <cstring>

namespace synth {
namespace {

using ui::Style;
constexpr std::size_t kScopeLength = 4096;

// --- Playing from the computer keyboard and the mouse -----------------------------------------

struct TypingKey {
    ImGuiKey key;
    int semitone;
    const char* label;
};
// Two piano rows: Z to M with the black keys above them, and the octave above from Q to U.
constexpr std::array<TypingKey, 24> kTypingKeys{{
    {ImGuiKey_Z, 0, "Z"},  {ImGuiKey_S, 1, "S"},  {ImGuiKey_X, 2, "X"},  {ImGuiKey_D, 3, "D"},  {ImGuiKey_C, 4, "C"},
    {ImGuiKey_V, 5, "V"},  {ImGuiKey_G, 6, "G"},  {ImGuiKey_B, 7, "B"},  {ImGuiKey_H, 8, "H"},  {ImGuiKey_N, 9, "N"},
    {ImGuiKey_J, 10, "J"}, {ImGuiKey_M, 11, "M"}, {ImGuiKey_Q, 12, "Q"}, {ImGuiKey_2, 13, "2"}, {ImGuiKey_W, 14, "W"},
    {ImGuiKey_3, 15, "3"}, {ImGuiKey_E, 16, "E"}, {ImGuiKey_R, 17, "R"}, {ImGuiKey_5, 18, "5"}, {ImGuiKey_T, 19, "T"},
    {ImGuiKey_6, 20, "6"}, {ImGuiKey_Y, 21, "Y"}, {ImGuiKey_7, 22, "7"}, {ImGuiKey_U, 23, "U"},
}};

int lowestNote(const PanelState& state) { return 12 * (state.octave + 1); }
void changeOctave(PanelState& state, int by) { state.octave = std::clamp(state.octave + by, 0, 7); }

void press(AudioEngine& engine, PlayingKey k, int velocity) { engine.pushMidi(noteOnEvent(k.channel, k.note, velocity)); }
void release(AudioEngine& engine, PlayingKey k) { engine.pushMidi(noteOffEvent(k.channel, k.note)); }

/// Open or close the help. It and mapping mode both give clicks another meaning, so only one can be on.
void showHelp(PanelState& state, bool on) {
    state.help = on;
    state.helpTopic.clear();
    if (on) state.mapping = false;
}

void playFromKeyboard(PanelState& state, AudioEngine& engine) {
    const ImGuiIO& io = ImGui::GetIO();
    // Let go by looking at the key itself. A release that happens in a text field, with Ctrl down or
    // after switching windows would otherwise leave the note hanging.
    for (auto it = state.typedKeys.begin(); it != state.typedKeys.end();) {
        if (ImGui::IsKeyDown(static_cast<ImGuiKey>(it->first))) {
            ++it;
            continue;
        }
        release(engine, it->second);
        it = state.typedKeys.erase(it);
    }
    if (io.WantTextInput || io.KeyAlt || io.KeySuper) return;
    if (io.KeyCtrl) {
        const auto pressed = [](ImGuiKey a, ImGuiKey b) { return ImGui::IsKeyPressed(a) || ImGui::IsKeyPressed(b); };
        if (pressed(ImGuiKey_Equal, ImGuiKey_KeypadAdd)) state.prefs = withFontChange(state.prefs, 1);
        if (pressed(ImGuiKey_Minus, ImGuiKey_KeypadSubtract)) state.prefs = withFontChange(state.prefs, -1);
        if (pressed(ImGuiKey_0, ImGuiKey_Keypad0)) state.prefs.fontSize = UiPrefs::kFontDefault;
        return;
    }
    for (const TypingKey& k : kTypingKeys) {
        const int note = lowestNote(state) + k.semitone;
        if (note > 127 || !ImGui::IsKeyPressed(k.key, false) || state.typedKeys.count(k.key)) continue;
        // Typing plays the track you are looking at.
        const PlayingKey playing{engine.tracks().selectedIndex(), note};
        state.typedKeys[k.key] = playing;
        press(engine, playing, 100);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Comma)) changeOctave(state, -1);
    if (ImGui::IsKeyPressed(ImGuiKey_Period)) changeOctave(state, 1);
    if (ImGui::IsKeyPressed(ImGuiKey_F1, false)) showHelp(state, !state.help);
    // In the editor, Space plays what is edited there.
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false) && !state.soundEditor.focused) engine.clock().setPlaying(!engine.clock().playing());
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        // An open menu is what Escape is about; it takes another one to silence the synth.
        if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) ImGui::ClosePopupToLevel(0, false);
        else if (state.soundEditor.focused) state.soundEditor.open = false;
        else if (!state.mapTarget.empty()) state.mapTarget.clear();
        else if (state.mapping) state.mapping = false;
        else if (state.help) state.help = false;
        else engine.panic();
    }
}

void drawPiano(const Style& s, PanelState& state, AudioEngine& engine) {
    const float h = 4.2f * s.px, buttonW = 2.2f * s.px;
    ImGui::BeginGroup();
    if (ui::button(s, "+##oct", false, ImVec2(buttonW, h * 0.5f - 0.1f * s.px))) changeOctave(state, 1);
    ui::hint("Move the computer keyboard up an octave (period key).");
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - ImGui::GetStyle().ItemSpacing.y + 0.2f * s.px);
    if (ui::button(s, "−##oct", false, ImVec2(buttonW, h * 0.5f - 0.1f * s.px))) changeOctave(state, -1);
    ui::hint("Move the computer keyboard down an octave (comma key).");
    ImGui::EndGroup();
    ImGui::SameLine();

    constexpr std::array<int, 7> whites{0, 2, 4, 5, 7, 9, 11};
    const float avail = ImGui::GetContentRegionAvail().x;
    const int octaves = std::clamp(static_cast<int>(avail / (7 * 1.7f * s.px)), 1, 7);
    const int first = std::clamp(lowestNote(state) - 12 * ((octaves - 2) / 2), 12, 12 * (10 - octaves) + 12);
    const float w = avail / static_cast<float>(octaves * 7), blackW = w * 0.62f, blackH = h * 0.6f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("piano", ImVec2(avail, h));
    ui::explain(s, "piano");

    const auto noteAt = [&](ImVec2 m) {
        const float x = m.x - p.x, y = m.y - p.y;
        if (y < blackH) {
            for (int o = 0; o < octaves; ++o)
                for (int i = 0; i < 7; ++i) {
                    if (i == 2 || i == 6) continue;
                    if (std::fabs(x - w * static_cast<float>(o * 7 + i + 1)) < blackW * 0.5f)
                        return first + 12 * o + whites[static_cast<std::size_t>(i)] + 1;
                }
        }
        const int k = std::clamp(static_cast<int>(x / w), 0, octaves * 7 - 1);
        return first + 12 * (k / 7) + whites[static_cast<std::size_t>(k % 7)];
    };
    std::optional<int> under;
    if (ImGui::IsItemActive()) under = std::min(127, noteAt(ImGui::GetMousePos()));
    if (state.mouseKey && (!under || *under != state.mouseKey->note)) {
        release(engine, *state.mouseKey);
        state.mouseKey.reset();
    }
    if (under && !state.mouseKey) {
        state.mouseKey = PlayingKey{engine.tracks().selectedIndex(), *under};
        // Further down the key is louder, like many pads.
        const float depth = clampf((ImGui::GetMousePos().y - p.y) / h, 0.f, 1.f);
        press(engine, *state.mouseKey, 50 + static_cast<int>(77.f * depth));
    }

    const Track& played = engine.tracks().selected();
    const auto labelOf = [&](int note) -> const char* {
        const int k = note - lowestNote(state);
        return k >= 0 && k < 24 ? kTypingKeys[static_cast<std::size_t>(k)].label : "";
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 ivory = IM_COL32(236, 233, 226, 255), ebony = IM_COL32(28, 30, 34, 255), edge = IM_COL32(120, 118, 112, 255);
    const float round = 0.2f * s.px;
    for (int k = 0; k < octaves * 7; ++k) {
        const int note = first + 12 * (k / 7) + whites[static_cast<std::size_t>(k % 7)];
        const ImVec2 a(p.x + w * static_cast<float>(k), p.y), b(a.x + w - 1.f, p.y + h);
        dl->AddRectFilled(a, b, played.showsNote(note) ? packColor(s.theme.accent) : ivory, round, ImDrawFlags_RoundCornersBottom);
        dl->AddRect(a, b, edge, round, ImDrawFlags_RoundCornersBottom);
        const std::string label = k % 7 == 0 ? noteName(note) : labelOf(note);
        const ImU32 ink = played.showsNote(note) ? packColor(s.theme.onAccent) : IM_COL32(60, 62, 66, 255);
        ui::textAt(s.small, ImVec2(a.x, b.y - 1.2f * s.px), w, 0.5f, ink, label);
        if (k % 7 == 0 && labelOf(note)[0]) ui::textAt(s.small, ImVec2(a.x, b.y - 2.2f * s.px), w, 0.5f, ink, labelOf(note));
    }
    for (int k = 0; k < octaves * 7; ++k) {
        if (k % 7 == 2 || k % 7 == 6) continue;
        const int note = first + 12 * (k / 7) + whites[static_cast<std::size_t>(k % 7)] + 1;
        const float x = p.x + w * static_cast<float>(k + 1);
        const ImVec2 a(x - blackW * 0.5f, p.y), b(x + blackW * 0.5f, p.y + blackH);
        dl->AddRectFilled(a, b, played.showsNote(note) ? packColor(s.theme.accent) : ebony, round, ImDrawFlags_RoundCornersBottom);
        ui::textAt(s.small, ImVec2(a.x, b.y - 1.15f * s.px), blackW, 0.5f,
                   played.showsNote(note) ? packColor(s.theme.onAccent) : IM_COL32(215, 215, 215, 255), labelOf(note));
    }
}

// --- Top bar -----------------------------------------------------------------------------------

/// Play, the tempo and the click. They are shared by the loops and sequencers of all tracks.
void drawTransport(const Style& s, AudioEngine& engine) {
    static const ParamInfo tempo{"bpm", "Tempo", 40, 240, 120, "BPM", ParamCurve::Linear, false, 1};
    const bool playing = engine.clock().playing();
    ui::flow(6.f * s.px);
    if (ui::button(s, playing ? "■ Stop##all" : "▶ Play##all", playing, ImVec2(5.2f * s.px, 0))) engine.clock().setPlaying(!playing);
    ui::hint(playing ? "Stop everything: the song, the loops, the sequencers and the click (space bar)."
                     : "Play everything together: the song if it is on, or else the loops and sequencers that are on, and the click (space bar).");
    ui::mappable(s, "transport.play");
    ui::flow(8.f * s.px);
    ui::slider(s, {tempo, engine.clock().bpm(), [&](float v) { engine.clock().setBpm(v); }, "transport.tempo"}, 8.f * s.px,
               paramText(tempo, engine.clock().bpm()));
    ui::flow(ui::signWidth());
    if (ui::signButton(s, "Click", engine.metronome().on())) engine.metronome().setOn(!engine.metronome().on());
    ui::hint("A click on every beat while playing. It helps when you record a loop.");
    ui::mappable(s, "transport.click");
}

void settingsPopup(const Style& s, PanelState& state, AudioEngine& engine, const HostInfo& host) {
    if (!ImGui::BeginPopup("Settings")) return;
    UiPrefs& p = state.prefs;
    const float column = 8.f * s.px, field = 17.f * s.px;
    const auto heading = [&](const char* text) {
        ImGui::Spacing();
        ImGui::PushFont(s.bold);
        ImGui::SeparatorText(text);
        ImGui::PopFont();
    };
    const auto label = [&](const char* text) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(text);
        ImGui::SameLine(column);
    };
    /// Offer "none chosen" first, and keep showing a chosen device while it is unplugged.
    const auto devicePicker = [&](const char* id, const char* none, const std::vector<std::string>& devices,
                                  std::string& chosen) {
        std::vector<std::string> items{none};
        items.insert(items.end(), devices.begin(), devices.end());
        auto at = std::find(items.begin() + 1, items.end(), chosen);
        if (!chosen.empty() && at == items.end()) at = items.insert(items.end(), chosen + " (not connected)");
        const int current = chosen.empty() ? 0 : static_cast<int>(at - items.begin());
        const int picked = ui::pick(id, items, current, field);
        if (picked == 0) chosen.clear();
        else if (picked > 0 && picked <= static_cast<int>(devices.size())) chosen = devices[static_cast<std::size_t>(picked - 1)];
    };

    heading("Look");
    label("Text size");
    if (ui::button(s, "A−")) p = withFontChange(p, -1);
    ImGui::SameLine();
    if (ui::button(s, "A+")) p = withFontChange(p, 1);
    ImGui::SameLine();
    ImGui::Text("%d", p.fontSize);
    ImGui::SameLine();
    if (ui::button(s, "Reset")) p.fontSize = UiPrefs::kFontDefault;
    label("Theme");
    if (ui::button(s, "Dark", p.dark)) p.dark = true;
    ImGui::SameLine();
    if (ui::button(s, "Light", !p.dark)) p.dark = false;
    label("Piano");
    if (ui::toggle(s, "piano", p.showKeyboard)) p.showKeyboard = !p.showKeyboard;
    label("Tall mixer");
    if (ui::toggle(s, "tall mixer", p.tallMixer)) p.tallMixer = !p.tallMixer;

    heading("Audio");
    label("Output");
    devicePicker("##audio", "System default", host.audioDevices, p.audioDevice);
    label("Sample rate");
    for (const int rate : {44100, 48000}) {
        if (ui::button(s, rate == 44100 ? "44.1 kHz" : "48 kHz", p.sampleRate == rate)) p.sampleRate = rate;
        ImGui::SameLine();
    }
    ImGui::NewLine();
    label("Buffer");
    for (const int size : {64, 128, 256, 512, 1024}) {
        if (ui::button(s, std::to_string(size).c_str(), p.bufferSize == size)) p.bufferSize = size;
        ui::hint("Smaller reacts faster. Larger is safer if you hear crackles.");
        ImGui::SameLine();
    }
    ImGui::NewLine();
    label("Processor");
    if (ui::toggle(s, "cores", engine.tracks().parallel())) engine.tracks().setParallel(!engine.tracks().parallel());
    ImGui::SameLine();
    ImGui::TextUnformatted("Spread tracks over several cores");

    heading("Microphone");
    ui::micSettings(s, state, engine, column, field);
    if (!state.mic.wanted) ImGui::TextDisabled("It is off until you add a mic track.");

    heading("MIDI");
    label("Keyboard");
    if (host.midiProblem.empty()) {
        devicePicker("##midi", "All connected devices", host.midiDevices, p.midiDevice);
        ui::hint("Other programs that send MIDI are only heard when you choose them here.");
    } else {
        ImGui::TextWrapped("Not available: %s", host.midiProblem.c_str());
    }
    label("Notes go to");
    const auto routing = [&](const char* name, Routing r, const char* what) {
        if (ui::button(s, name, engine.tracks().routing() == r)) engine.tracks().setRouting(r);
        ui::hint(what);
    };
    routing("Selected track", Routing::Selected, "Your keyboard plays the track that is selected on the panel.");
    ui::flow(ui::buttonWidth("Track by channel"));
    routing("Track by channel", Routing::ByChannel, "MIDI channel 1 plays track 1, channel 2 plays track 2, and so on.");
    ui::flow(ui::buttonWidth("Next free track"));
    routing("Next free track", Routing::RoundRobin, "Each new note takes the next free track, so a chord is shared out among different sounds.");
    ui::flow(ui::buttonWidth("All tracks"));
    routing("All tracks", Routing::Layered, "Every track plays every note, so different sounds stack up into one.");
    label("Pitch bend");
    NoteSettings& notes = engine.tracks().selected().notes();
    ui::slider(s, ui::valueOf(notes, NoteSettings::PBend), 8.f * s.px,
               "±" + paramText(notes.paramInfo(NoteSettings::PBend), notes.param(NoteSettings::PBend)));
    ImGui::SameLine();
    ImGui::TextDisabled("for track %d", engine.tracks().selectedIndex() + 1);

    ImGui::Spacing();
    if (ui::button(s, "Look for devices again")) state.refreshDevices = true;
    ImGui::EndPopup();
}

/// Whether an item fits behind the last one, in the same row.
bool roomFor(float width) {
    const float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    return ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right;
}

/// Show a long message below the top bar, over the panel. In the bar it would need a row of its own, and everything
/// below would move while somebody aims at it. It lets clicks through.
void floatingNote(const Style& s, const std::string& text) {
    const float pad = 0.6f * s.px, right = ImGui::GetWindowPos().x + ImGui::GetWindowSize().x;
    const float wrap = std::min(ImGui::GetWindowSize().x - 4 * pad, 60.f * s.px);
    const ImVec2 size = ImGui::CalcTextSize(text.c_str(), nullptr, false, wrap);
    const ImVec2 b(right - pad, ImGui::GetWindowPos().y + ImGui::GetWindowSize().y + 0.3f * s.px + size.y + 2 * pad);
    const ImVec2 a(b.x - size.x - 2 * pad, b.y - size.y - 2 * pad);
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    dl->AddRectFilled(a, b, packColor(s.theme.control), 0.4f * s.px);
    dl->AddRect(a, b, packColor(s.theme.accent), 0.4f * s.px);
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(a.x + pad, a.y + pad), packColor(s.theme.text), text.c_str(), nullptr, wrap);
}

void drawStatus(const Style& s, const PanelState& state, AudioEngine& engine, const HostInfo& host) {
    std::string text, played;
    ImVec4 color = s.theme.muted;
    if (ImGui::GetTime() < state.messageUntil) {
        text = state.message;
        color = s.theme.text;
    } else if (!host.audioRunning) {
        text = "No sound: " + host.audioStatus;
        color = s.theme.accent;
    } else if (state.exports.job) {
        return;  // its progress stands here
    } else {
        const int note = engine.lastNote();
        text = host.audioStatus + "  ·  CPU " + std::to_string(std::lround(engine.load() * 100.f)) + "%";
        if (note >= 0) played = "  ·  " + noteName(note & 127) + " on channel " + std::to_string((note >> 8) + 1);
    }
    const float all = ImGui::CalcTextSize(text.c_str()).x;
    if (ImGui::GetTime() < state.messageUntil && !roomFor(all)) {
        floatingNote(s, text);
        return;
    }
    const float width = std::min(all, ImGui::GetContentRegionAvail().x);
    ui::flow(width);
    // The last note is shown only where there is room. On a line of its own, it would move the panel while someone plays.
    if (all + ImGui::CalcTextSize(played.c_str()).x <= ImGui::GetContentRegionAvail().x) text += played;
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopStyleColor();
    ui::explain(s, "status");
}

void drawTopBar(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets, Controllers& controllers,
                const HostInfo& host) {
    // Settings and text size keep working in mapping mode; what a controller can do is outlined instead.
    const Style plain{s.theme, s.px, s.bold, s.small};
    // Close stays in the corner, where one looks for it. Everything else wraps to the left of it.
    const float closeW = ui::buttonWidth("Close") + ImGui::GetStyle().ItemSpacing.x;
    ImGui::BeginChild("tools", ImVec2(ImGui::GetContentRegionAvail().x - closeW, 0), ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PushFont(s.bold);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Synthia");
    ImGui::PopFont();
    ImGui::SameLine();
    ImGui::BeginDisabled(state.help);
    ui::drawProjects(s, state, engine, presets, controllers);
    ui::flow(ui::buttonWidth("Setups…"));
    ui::drawSetups(s, state, engine, presets);
    ImGui::BeginDisabled(state.mapping);
    drawTransport(s, engine);
    ImGui::EndDisabled();
    ui::flow(ui::buttonWidth("A−"));
    if (ui::button(s, "A−")) state.prefs = withFontChange(state.prefs, -1);
    ui::hint("Make everything smaller (" SYNTH_CTRL " and minus). " SYNTH_CTRL " and 0 resets.");
    ui::explain(s, "size");
    ui::flow(ui::buttonWidth("A+"));
    if (ui::button(s, "A+")) state.prefs = withFontChange(state.prefs, 1);
    ui::hint("Make everything larger (" SYNTH_CTRL " and plus). " SYNTH_CTRL " and 0 resets.");
    ui::explain(s, "size");
    ui::flow(ui::signWidth());
    if (ui::signButton(s, "Settings")) {
        state.refreshDevices = true;
        ImGui::OpenPopup("Settings");
    }
    ui::hint("Settings: text size, colors, sound card, MIDI and microphone.");
    ui::explain(s, "settings");
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + 0.3f * s.px), ImGuiCond_Appearing);
    settingsPopup(plain, state, engine, host);
    ui::flow(ui::buttonWidth("Map controls"));
    if (ui::button(s, "Map controls", state.mapping)) {
        state.mapping = !state.mapping;
        state.mapNote.clear();
    }
    ui::hint("Assign anything on the panel to the buttons, pads and faders of a MIDI controller.");
    ui::explain(s, "map");
    ui::flow(ui::buttonWidth("Panic"));
    ImGui::BeginDisabled(state.mapping);
    if (ui::litButton(s, "Panic", true, s.theme.danger, s.theme.onDanger)) engine.panic();
    ImGui::EndDisabled();
    ui::hint("Silence everything at once (Escape).");
    ui::mappable(s, "transport.panic");
    ImGui::EndDisabled();
    ui::flow(ui::signWidth());
    if (ui::signButton(s, "Help", state.help)) showHelp(state, !state.help);
    ui::hint("Help: click anything to read about it (F1).");
    ui::drawExportProgress(s, state);
    drawStatus(s, state, engine, host);
    ImGui::EndChild();
    ImGui::SameLine();
    ui::drawClose(plain, state, engine, presets);
}

/// A bar across the top of a section that folds it away. Returns whether the section is open.
bool sectionHeader(const Style& s, const char* title, const std::string& note, bool& open) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 size(ImGui::GetContentRegionAvail().x, em::kRow * s.px);
    if (ImGui::InvisibleButton(title, size)) open = !open;
    const bool hot = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hot) dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), packColor(s.theme.control), 0.3f * s.px);
    const float r = 0.28f * s.px;
    const ImVec2 c(p.x + 0.6f * s.px, p.y + size.y * 0.5f);
    const ImU32 ink = packColor(s.theme.text);
    if (open) dl->AddTriangleFilled(ImVec2(c.x - r, c.y - r * 0.6f), ImVec2(c.x + r, c.y - r * 0.6f), ImVec2(c.x, c.y + r * 0.8f), ink);
    else dl->AddTriangleFilled(ImVec2(c.x - r * 0.6f, c.y - r), ImVec2(c.x + r * 0.8f, c.y), ImVec2(c.x - r * 0.6f, c.y + r), ink);
    const float titleW = s.bold->CalcTextSizeA(s.bold->FontSize, FLT_MAX, 0.f, title).x;
    ui::textAt(s.bold, ImVec2(p.x + 1.4f * s.px, p.y + (size.y - s.bold->FontSize) * 0.5f), titleW, 0.f, ink, title);
    ui::textAt(s.small, ImVec2(p.x + 1.4f * s.px + titleW + 0.8f * s.px, p.y + (size.y - s.small->FontSize) * 0.5f),
               std::max(0.f, size.x - titleW - 3.f * s.px), 0.f, packColor(s.theme.muted), note);
    return open;
}

/// Draw a bar that is as tall as its content.
template <typename Fn>
void bar(const Style& s, const char* id, Fn content) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, s.theme.bar);
    ImGui::BeginChild(id, ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    content();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

}  // namespace

void drawPanel(PanelState& state, AudioEngine& engine, PresetStore& presets, Controllers& controllers, const HostInfo& host,
               const Theme& theme, const Fonts& fonts) {
    ui::Mapping mapping{controllers, engine.tracks().selectedIndex(), state.mapTarget, false, {}};
    ui::Help help{controllers.targets(), state.helpTopic, state.helpReveal};
    const Style s{theme, fonts.px, fonts.bold, fonts.small, state.mapping ? &mapping : nullptr, state.help ? &help : nullptr};
    if (!state.mapping) {
        controllers.mapper().listen(false);
        state.mapTarget.clear();
        state.mapHeard.reset();
    }
    ui::followControllers(state, engine, presets, controllers);
    ui::followRecorder(state, engine, presets);
    ui::followSongRecording(state, engine);
    ui::followFaderMoves(state, engine);
    ui::followExports(state, engine, presets, controllers);
    ui::followLeaving(state, engine, presets);
    state.mic = host.mic;
    ui::followMic(state, engine);
    if (ImGui::GetTime() >= state.editedCheck) {
        for (int v = 0; v < engine.tracks().trackCount(); ++v) state.edited[static_cast<std::size_t>(v)] = presets.edited(engine, v);
        state.editedCheck = ImGui::GetTime() + 0.5;
    }
    for (float x = 0.f; engine.scope().pop(x);) state.scope.push_back(x);
    while (state.scope.size() > kScopeLength) state.scope.pop_front();
    engine.watchMix(state.prefs.showVisualizer);
    state.mixPicture.follow(engine);
    playFromKeyboard(state, engine);

    ImGui::SetNextWindowPos(ImVec2(0, 0));
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const bool helping = state.help;  // a click below may change it
    const float helpW = helping ? ui::helpWidth(display.x, s.px) : 0.f;
    ImGui::SetNextWindowSize(ImVec2(display.x - helpW, display.y));
    ImGui::Begin("Synthia", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    // Disabled widgets look the same as others. In mapping mode the outlines tell what can be clicked.
    ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, s.mapping || s.help ? 1.f : ImGui::GetStyle().DisabledAlpha);
    bar(s, "top", [&] { drawTopBar(s, state, engine, presets, controllers, host); });
    if (s.mapping) bar(s, "mapping", [&] { ui::drawMappingBar(s, state, engine, controllers, host); });

    // The top and bottom bars stay put; only the selected track's page scrolls. The bottom bar's height is
    // known from the last frame, because it depends on how its content wraps.
    ImGuiStorage* store = ImGui::GetStateStorage();
    const ImGuiID heightId = ImGui::GetID("bottom height");
    const float bottomH = store->GetFloat(heightId, 9.f * s.px);
    const float pageH = std::max(8.f * s.px, ImGui::GetContentRegionAvail().y - bottomH - ImGui::GetStyle().ItemSpacing.y);
    ImGui::BeginChild("page", ImVec2(0, pageH), ImGuiChildFlags_None, ImGuiWindowFlags_AlwaysVerticalScrollbar);
    /// Draw a section's content. In mapping mode its widgets only show and take assignments.
    const auto content = [&](bool ofSelectedTrack, auto draw) {
        mapping.followSelection = ofSelectedTrack;
        ImGui::BeginDisabled(s.mapping || s.help);
        draw();
        ImGui::EndDisabled();
        mapping.followSelection = false;
    };
    const int count = engine.tracks().trackCount();
    const auto label = [&](int v) { return std::to_string(v + 1) + " (" + presets.shownName(engine, v) + ")"; };
    if (sectionHeader(s, "Tracks", (count == 1 ? "1 track" : std::to_string(count) + " tracks") + ", showing " +
                                       label(engine.tracks().selectedIndex()), state.prefs.showTracks))
        content(false, [&] { ui::drawTracks(s, state, engine, presets); });

    // Each track keeps its own focus. Selecting another one above already counts for this frame.
    const int number = engine.tracks().selectedIndex();
    Track& track = engine.tracks().track(number);
    ImGui::PushID(number);
    const bool both = track.arp().on() && track.seq().on();
    const bool spreads = std::min(track.noteCount(), track.seq().usedRows()) > 1 || track.arp().choice(Arpeggiator::PChord) > 0 || track.arp().choice(Arpeggiator::POctaves) > 1;
    const std::string notesOn =
        engine.song().on()   ? "The song decides when the sequencer plays"
        : both && !spreads ? "Add a chord or more octaves, or the arpeggiator only repeats the note of each step"
        : both           ? "The sequencer plays through the arpeggiator"
                         : std::string(track.arp().on() ? "Arpeggiator on" : "Arpeggiator off") +
                               (track.seq().on() ? ", sequencer on" : ", sequencer off");
    if (!track.mic().on() && sectionHeader(s, "Arpeggiator and sequencer", notesOn, state.prefs.showNotes))
        content(true, [&] { ui::drawNotes(s, state, engine, track, number); });
    if (sectionHeader(s, "Sound", "Solid arrows carry sound, dashed arrows move a setting", state.prefs.showSound))
        content(true, [&] { ui::drawSound(s, state, engine, track); });
    int effectsOn = 0;
    for (const Effect* fx : track.effects()) effectsOn += fx->on() ? 1 : 0;
    if (sectionHeader(s, "Effects", std::to_string(effectsOn) + " of 10 on", state.prefs.showEffects))
        content(true, [&] { ui::drawEffects(s, state, engine, track); });
    ImGui::PopID();
    // Everything above is about one track. The song is about all of them, so it comes after that.
    if (sectionHeader(s, "Song", ui::songNote(engine), state.prefs.showSong))
        content(false, [&] { ui::drawSong(s, state, engine, presets); });
    if (sectionHeader(s, "Visualizer", ui::visualizerNote(state), state.prefs.showVisualizer))
        content(false, [&] { ui::drawVisualizer(s, state, engine, presets); });
    ImGui::EndChild();

    bar(s, "bottom", [&] {
        content(false, [&] { ui::drawMixer(s, state, engine, presets, state.prefs.tallMixer && ImGui::GetIO().DisplaySize.y > 40.f * s.px); });
        // In a very low window the controls need the room more than the piano does.
        if (state.prefs.showKeyboard && ImGui::GetIO().DisplaySize.y > 32.f * s.px) drawPiano(s, state, engine);
    });
    store->SetFloat(heightId, ImGui::GetItemRectSize().y);
    ImGui::PopStyleVar();
    if (!mapping.clicked.empty()) {
        // Clicking a track's number also shows that track, or its controls couldn't be reached in this mode.
        if (const auto id = trackIn(mapping.clicked); id && id->rest == "select") engine.tracks().setSelected(id->track);
        state.mapTarget = mapping.clicked;
        state.mapNote.clear();
    }
    ImGui::End();
    ui::drawSoundEditor(s, state, engine);
    ui::drawLeaveQuestion(Style{theme, fonts.px, fonts.bold, fonts.small}, state, engine, presets);
    if (!helping) return;
    ui::finishHelp(s, state, help);
    ImGui::SetNextWindowPos(ImVec2(display.x - helpW, 0));
    ImGui::SetNextWindowSize(ImVec2(helpW, display.y));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme.bar);
    ImGui::Begin("Help", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ui::drawHelp(Style{theme, fonts.px, fonts.bold, fonts.small}, state, engine);
    ImGui::End();
    ImGui::PopStyleColor();
}

}  // namespace synth
