// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/app.h"

#include "core/param_text.h"
#include "gui/cards.h"
#include "gui/widgets.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace synth {
namespace {

using ui::Style;
constexpr std::size_t kScopeLength = 4096;

void say(PanelState& state, std::string text, double seconds = 5.0) {
    state.message = std::move(text);
    state.messageUntil = ImGui::GetTime() + seconds;
}

/// Tell the user about a preset action: the reason if it failed, otherwise `success`.
bool report(PanelState& state, PresetResult r, const std::string& success = {}) {
    if (r != PresetResult::Ok) say(state, presetMessage(r), 8.0);
    else if (!success.empty()) say(state, success);
    return r == PresetResult::Ok;
}

/// Load a preset through `load`. Nothing is lost if the old sound had unsaved changes.
template <typename Fn>
void changePreset(PanelState& state, AudioEngine& engine, PresetStore& presets, Fn load) {
    const std::string before = presets.current();
    const bool edited = presets.edited(engine);
    const bool ok = report(state, load());
    if (ok && edited) say(state, "Your changes to \u201C" + before + "\u201D weren't saved. \u201CMore\u2026\u201D brings them back.", 10.0);
    state.editedCheck = 0.0;
}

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
        // Typing plays the voice you are looking at.
        const PlayingKey playing{engine.voices().selectedIndex(), note};
        state.typedKeys[k.key] = playing;
        press(engine, playing, 100);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Comma)) changeOctave(state, -1);
    if (ImGui::IsKeyPressed(ImGuiKey_Period)) changeOctave(state, 1);
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) engine.clock().setPlaying(!engine.clock().playing());
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) engine.panic();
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
        state.mouseKey = PlayingKey{engine.voices().selectedIndex(), *under};
        // Further down the key is louder, like many pads.
        const float depth = clampf((ImGui::GetMousePos().y - p.y) / h, 0.f, 1.f);
        press(engine, *state.mouseKey, 50 + static_cast<int>(77.f * depth));
    }

    const int sounding = engine.voices().selected().soundingNote();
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
        dl->AddRectFilled(a, b, note == sounding ? packColor(s.theme.accent) : ivory, round, ImDrawFlags_RoundCornersBottom);
        dl->AddRect(a, b, edge, round, ImDrawFlags_RoundCornersBottom);
        const std::string label = k % 7 == 0 ? noteName(note) : labelOf(note);
        const ImU32 ink = note == sounding ? packColor(s.theme.onAccent) : IM_COL32(60, 62, 66, 255);
        ui::textAt(s.small, ImVec2(a.x, b.y - 1.2f * s.px), w, 0.5f, ink, label);
        if (k % 7 == 0 && labelOf(note)[0]) ui::textAt(s.small, ImVec2(a.x, b.y - 2.2f * s.px), w, 0.5f, ink, labelOf(note));
    }
    for (int k = 0; k < octaves * 7; ++k) {
        if (k % 7 == 2 || k % 7 == 6) continue;
        const int note = first + 12 * (k / 7) + whites[static_cast<std::size_t>(k % 7)] + 1;
        const float x = p.x + w * static_cast<float>(k + 1);
        const ImVec2 a(x - blackW * 0.5f, p.y), b(x + blackW * 0.5f, p.y + blackH);
        dl->AddRectFilled(a, b, note == sounding ? packColor(s.theme.accent) : ebony, round, ImDrawFlags_RoundCornersBottom);
        ui::textAt(s.small, ImVec2(a.x, b.y - 1.15f * s.px), blackW, 0.5f,
                   note == sounding ? packColor(s.theme.onAccent) : IM_COL32(215, 215, 215, 255), labelOf(note));
    }
}

// --- Top bar -----------------------------------------------------------------------------------

/// A text field bound to a std::string.
bool nameField(const Style& s, const char* id, std::string& text) {
    std::array<char, 101> buf{};
    text.copy(buf.data(), buf.size() - 1);
    ImGui::SetNextItemWidth(16 * s.px);
    const bool enter = ImGui::InputText(id, buf.data(), buf.size(), ImGuiInputTextFlags_EnterReturnsTrue);
    text = buf.data();
    return enter;
}

void savePopup(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets) {
    if (!ImGui::BeginPopup("Save as")) return;
    ImGui::TextUnformatted("Name of the preset");
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enter = nameField(s, "##name", state.nameBuffer);
    const bool taken = presets.isUserPreset(state.nameBuffer);
    const bool valid = validPresetName(state.nameBuffer);
    if (taken) ImGui::TextDisabled("You already have a preset with that name.");
    ImGui::BeginDisabled(!valid);
    if (ui::button(s, taken ? "Replace it" : "Save", true) || (enter && valid && !taken)) {
        if (report(state, presets.save(engine, state.nameBuffer, taken), "Saved \u201C" + state.nameBuffer + "\u201D."))
            ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ui::button(s, "Cancel")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void managePopup(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets) {
    if (!ImGui::BeginPopup("Manage")) return;
    const std::string current = presets.current();
    if (ImGui::MenuItem("Start from scratch (Init)"))
        changePreset(state, engine, presets, [&] { return presets.load(engine, "Init"); });
    if (!presets.recoverable().empty() &&
        ImGui::MenuItem(("Bring back your changes to \u201C" + presets.recoverable() + "\u201D").c_str())) {
        presets.recover(engine);
        state.editedCheck = 0.0;
    }
    ImGui::Separator();
    if (presets.isUserPreset(current)) {
        ImGui::TextUnformatted("Rename");
        const bool enter = nameField(s, "##rename", state.nameBuffer);
        ImGui::SameLine();
        if (ui::button(s, "Rename") || enter) {
            if (report(state, presets.rename(current, state.nameBuffer), "Renamed.")) ImGui::CloseCurrentPopup();
        }
        ImGui::Separator();
        if (ImGui::BeginMenu("Delete this preset")) {
            if (ImGui::MenuItem(("Yes, delete \u201C" + current + "\u201D").c_str()))
                report(state, presets.remove(current), "Deleted \u201C" + current + "\u201D.");
            ImGui::EndMenu();
        }
    } else {
        ImGui::TextDisabled("Built-in presets can't be renamed or deleted.");
    }
    ImGui::EndPopup();
}

void drawPresets(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets) {
    const ImVec2 square(em::kRow * s.px, em::kRow * s.px);
    if (ui::button(s, "‹", false, square))
        changePreset(state, engine, presets, [&] { return presets.step(engine, -1); });
    ui::hint("Previous preset");
    ImGui::SameLine(0, 0.2f * s.px);
    const int picked = ui::pick("##preset", presets.names(), presets.index(), 13 * s.px);
    if (picked >= 0) {
        const std::string name = presets.names()[static_cast<std::size_t>(picked)];
        changePreset(state, engine, presets, [&] { return presets.load(engine, name); });
    }
    ImGui::SameLine(0, 0.2f * s.px);
    if (ui::button(s, "›", false, square))
        changePreset(state, engine, presets, [&] { return presets.step(engine, 1); });
    ui::hint("Next preset");

    ui::flow(ui::buttonWidth("Save"));
    const bool own = presets.isUserPreset(presets.current());
    const auto askName = [&] {
        state.nameBuffer = presets.current() == "Init" ? "" : presets.current();
        ImGui::OpenPopup("Save as");
    };
    if (ImGui::GetTime() >= state.editedCheck) {
        state.edited = presets.edited(engine);
        state.editedCheck = ImGui::GetTime() + 0.5;
    }
    if (ui::button(s, "Save", state.edited)) {
        state.editedCheck = 0.0;
        if (own) report(state, presets.save(engine, presets.current(), true), "Saved \u201C" + presets.current() + "\u201D.");
        else askName();
    }
    ui::hint(std::string(state.edited ? "There are changes that aren't saved. " : "") +
             (own ? "Save over this preset." : "Save as a preset of your own."));
    ui::flow(ui::buttonWidth("Save as…"));
    if (ui::button(s, "Save as…")) askName();
    ui::flow(ui::buttonWidth("More…"));
    if (ui::button(s, "More…")) {
        state.nameBuffer = presets.current();
        ImGui::OpenPopup("Manage");
    }
    savePopup(s, state, engine, presets);
    managePopup(s, state, engine, presets);
}

void drawTransport(const Style& s, AudioEngine& engine) {
    static const ParamInfo tempo{"bpm", "Tempo", 40, 240, 120, "BPM", ParamCurve::Linear, false, 1};
    const bool playing = engine.clock().playing();
    ui::flow(6.f * s.px);
    if (ui::button(s, playing ? "■ Stop" : "▶ Play", playing, ImVec2(5.2f * s.px, 0))) engine.clock().setPlaying(!playing);
    ui::hint("Start or stop the sequencers (space bar).");
    ui::flow(8.f * s.px);
    ui::slider(s, {tempo, engine.clock().bpm(), [&](float v) { engine.clock().setBpm(v); }}, 8.f * s.px,
               paramText(tempo, engine.clock().bpm()));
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
    if (ui::toggle(s, "cores", engine.voices().parallel())) engine.voices().setParallel(!engine.voices().parallel());
    ImGui::SameLine();
    ImGui::TextUnformatted("Spread voices over several cores");

    heading("MIDI");
    label("Keyboard");
    if (host.midiProblem.empty()) {
        devicePicker("##midi", "All connected devices", host.midiDevices, p.midiDevice);
    } else {
        ImGui::TextWrapped("Not available: %s", host.midiProblem.c_str());
    }
    label("Notes go to");
    const bool spread = engine.voices().routing() == Routing::RoundRobin;
    if (ui::button(s, "Voice by channel", !spread)) engine.voices().setRouting(Routing::ByChannel);
    ui::hint("MIDI channel 1 plays voice 1, channel 2 plays voice 2, and so on.");
    ImGui::SameLine();
    if (ui::button(s, "Next free voice", spread)) engine.voices().setRouting(Routing::RoundRobin);
    ui::hint("Each new note takes the next free voice, so one keyboard can play chords.");
    label("Pitch bend");
    NoteSettings& notes = engine.voices().selected().notes();
    ui::slider(s, ui::valueOf(notes, NoteSettings::PBend), 8.f * s.px,
               "±" + paramText(notes.paramInfo(NoteSettings::PBend), notes.param(NoteSettings::PBend)));
    ImGui::SameLine();
    ImGui::TextDisabled("for voice %d", engine.voices().selectedIndex() + 1);

    ImGui::Spacing();
    if (ui::button(s, "Look for devices again")) state.refreshDevices = true;
    ImGui::EndPopup();
}

void drawVoiceTabs(const Style& s, AudioEngine& engine) {
    VoiceManager& voices = engine.voices();
    const ImVec2 size = s.size(5.4f, em::kRow);
    for (int i = 0; i < voices.voiceCount(); ++i) {
        ImGui::PushID(i);
        if (i) ui::flow(size.x);
        if (ui::button(s, ("Voice " + std::to_string(i + 1)).c_str(), voices.selectedIndex() == i, size))
            voices.setSelected(i);
        // A light under each tab shows which voices sound.
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        const float level = clampf((linToDb(voices.voice(i).peak()) + 60.f) / 60.f, 0.f, 1.f);
        if (level > 0.f)
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(a.x, b.y + 0.08f * s.px),
                                                      ImVec2(a.x + (b.x - a.x) * level, b.y + 0.24f * s.px),
                                                      packColor(s.theme.modulation), 0.08f * s.px);
        ui::hint("Voice " + std::to_string(i + 1) + " has its own sound, and plays MIDI channel " + std::to_string(i + 1) + ".");
        ImGui::PopID();
    }
    const ImVec2 square(em::kRow * s.px, em::kRow * s.px);
    ui::flow(2 * square.x);
    ImGui::BeginDisabled(voices.voiceCount() <= 1);
    if (ui::button(s, "−##voices", false, square)) voices.setVoiceCount(voices.voiceCount() - 1);
    ImGui::EndDisabled();
    ui::hint("Use one voice less.");
    ImGui::SameLine(0, 0.2f * s.px);
    ImGui::BeginDisabled(voices.voiceCount() >= kMaxVoices);
    if (ui::button(s, "+##voices", false, square)) voices.setVoiceCount(voices.voiceCount() + 1);
    ImGui::EndDisabled();
    ui::hint("Use one voice more, up to eight.");
}

void drawStatus(const Style& s, const PanelState& state, AudioEngine& engine, const HostInfo& host) {
    std::string text;
    ImVec4 color = s.theme.muted;
    if (ImGui::GetTime() < state.messageUntil) {
        text = state.message;
        color = s.theme.text;
    } else if (!host.audioRunning) {
        text = "No sound: " + host.audioStatus;
        color = s.theme.accent;
    } else {
        const int note = engine.lastNote();
        text = host.audioStatus + "  ·  CPU " + std::to_string(std::lround(engine.load() * 100.f)) + "%";
        if (note >= 0) text += "  ·  " + noteName(note & 127) + " on channel " + std::to_string((note >> 8) + 1);
    }
    const float width = std::min(ImGui::CalcTextSize(text.c_str()).x, ImGui::GetContentRegionAvail().x);
    ui::flow(width);
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopStyleColor();
}

void drawTopBar(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets, const HostInfo& host) {
    ImGui::PushFont(s.bold);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Synthia");
    ImGui::PopFont();
    ImGui::SameLine();
    drawPresets(s, state, engine, presets);
    drawTransport(s, engine);
    ui::flow(ui::buttonWidth("A−"));
    if (ui::button(s, "A−")) state.prefs = withFontChange(state.prefs, -1);
    ui::hint("Make everything smaller (Ctrl and minus). Ctrl and 0 resets.");
    ui::flow(ui::buttonWidth("A+"));
    if (ui::button(s, "A+")) state.prefs = withFontChange(state.prefs, 1);
    ui::hint("Make everything larger (Ctrl and plus). Ctrl and 0 resets.");
    ui::flow(ui::buttonWidth("Settings"));
    if (ui::button(s, "Settings")) {
        state.refreshDevices = true;
        ImGui::OpenPopup("Settings");
    }
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + 0.3f * s.px), ImGuiCond_Appearing);
    settingsPopup(s, state, engine, host);
    ui::flow(ui::buttonWidth("Panic"));
    ImGui::PushStyleColor(ImGuiCol_Button, s.theme.danger);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, s.theme.danger);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, s.theme.danger);
    ImGui::PushStyleColor(ImGuiCol_Text, s.theme.onDanger);
    if (ImGui::Button("Panic")) engine.panic();
    ImGui::PopStyleColor(4);
    ui::hint("Silence everything at once (Escape).");
    drawVoiceTabs(s, engine);
    drawStatus(s, state, engine, host);
}

// --- Bottom bar --------------------------------------------------------------------------------

void drawMixer(const Style& s, PanelState& state, AudioEngine& engine) {
    static const ParamInfo level{"level", "Level", kSilentDb, kMaxMixDb, 0, "dB", ParamCurve::Linear, false};
    static const ParamInfo pan{"pan", "Pan", -1, 1, 0, "%", ParamCurve::Linear, false};
    FinalMixer& mix = engine.voices().mixer();
    const int count = engine.voices().voiceCount();
    const float gap = ImGui::GetStyle().ItemSpacing.x, knobW = 1.6f * s.px + 0.3f * s.px;
    const float masterW = 15.f * s.px;
    const float room = ImGui::GetContentRegionAvail().x - masterW - gap;
    const int columns = std::clamp(static_cast<int>(room / (9.f * s.px)), 1, count);
    const float stripW = std::min(13.f * s.px, room / static_cast<float>(columns) - gap);
    for (int i = 0; i < count; ++i) {
        ImGui::PushID(i);
        if (i) ui::flow(stripW);
        const float db = mix.voiceLevelDb(i);
        const float peak = clampf((linToDb(engine.voices().voice(i).peak()) + 60.f) / 66.f, 0.f, 1.f);
        ui::slider(s, {level, db, [&mix, i](float v) { mix.setVoiceLevelDb(i, v); }}, stripW - knobW,
                   (stripW > 10.5f * s.px ? "Voice " : "") + std::to_string(i + 1) + ":  " + decibelText(db), peak);
        ImGui::SameLine(0, 0.3f * s.px);
        ui::miniKnob(s, {pan, mix.voicePan(i), [&mix, i](float v) { mix.setVoicePan(i, v); }});
        ImGui::PopID();
    }
    state.outputLevel = std::max(engine.takeOutputPeak(), state.outputLevel * std::exp(-6.f * ImGui::GetIO().DeltaTime));
    ui::flow(masterW);
    const float db = mix.masterDb();
    ImGui::PushID("master");
    ui::slider(s, {level, db, [&mix](float v) { mix.setMasterDb(v); }}, masterW - 4.6f * s.px, "Master:  " + decibelText(db),
               clampf((linToDb(state.outputLevel) + 60.f) / 60.f, 0.f, 1.f));
    ImGui::PopID();
    ImGui::SameLine(0, 0.4f * s.px);
    const bool limiting = mix.limiting();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(s.size(4.2f, 1.6f));
    ui::textAt(s.small, ImVec2(p.x, p.y + 0.3f * s.px), 4.2f * s.px, 0.f,
               packColor(limiting ? s.theme.accent : s.theme.muted), limiting ? "● Limit" : "○ Limit");
    ui::hint("Lights up while the limiter turns the mix down to prevent clipping.");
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

void drawPanel(PanelState& state, AudioEngine& engine, PresetStore& presets, const HostInfo& host, const Theme& theme,
               const Fonts& fonts) {
    const Style s{theme, fonts.px, fonts.bold, fonts.small};
    for (float x = 0.f; engine.scope().pop(x);) state.scope.push_back(x);
    while (state.scope.size() > kScopeLength) state.scope.pop_front();
    playFromKeyboard(state, engine);

    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::Begin("Synthia", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    bar(s, "top", [&] { drawTopBar(s, state, engine, presets, host); });

    // The top and bottom bars stay put; only the selected voice's page scrolls. The bottom bar's height is
    // known from the last frame, because it depends on how its content wraps.
    ImGuiStorage* store = ImGui::GetStateStorage();
    const ImGuiID heightId = ImGui::GetID("bottom height");
    const float bottomH = store->GetFloat(heightId, 9.f * s.px);
    const float pageH = std::max(8.f * s.px, ImGui::GetContentRegionAvail().y - bottomH - ImGui::GetStyle().ItemSpacing.y);
    // Each voice keeps its own scroll position and focus.
    Voice& voice = engine.voices().selected();
    ImGui::BeginChild("page", ImVec2(0, pageH), ImGuiChildFlags_None, ImGuiWindowFlags_AlwaysVerticalScrollbar);
    ImGui::PushID(engine.voices().selectedIndex());

    const std::string notesOn = std::string(voice.arp().on() ? "Arpeggiator on" : "Arpeggiator off") +
                                (voice.seq().on() ? ", sequencer on" : ", sequencer off");
    if (sectionHeader(s, "Arpeggiator and sequencer", notesOn, state.prefs.showNotes)) ui::drawNotes(s, state, voice);
    if (sectionHeader(s, "Sound", "Solid arrows carry sound, dashed arrows move a setting", state.prefs.showSound))
        ui::drawSound(s, state, engine, voice);
    int effectsOn = 0;
    for (const Effect* fx : voice.effects()) effectsOn += fx->on() ? 1 : 0;
    if (sectionHeader(s, "Effects", std::to_string(effectsOn) + " of 10 on", state.prefs.showEffects))
        ui::drawEffects(s, state, engine, voice);
    ImGui::PopID();
    ImGui::EndChild();

    bar(s, "bottom", [&] {
        drawMixer(s, state, engine);
        // In a very low window the controls need the room more than the piano does.
        if (state.prefs.showKeyboard && ImGui::GetIO().DisplaySize.y > 32.f * s.px) drawPiano(s, state, engine);
    });
    store->SetFloat(heightId, ImGui::GetItemRectSize().y);
    ImGui::End();
}

}  // namespace synth
