// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/app.h"

#include "core/param_text.h"
#include "gui/cards.h"
#include "gui/widgets.h"
#include "imgui_internal.h"  // ClosePopupToLevel: ImGui has no public way to close a menu from outside it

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

/// Load a preset into the selected voice through `load`. Nothing is lost if the old sound had unsaved changes.
template <typename Fn>
void changePreset(PanelState& state, AudioEngine& engine, PresetStore& presets, Fn load) {
    const int voice = engine.voices().selectedIndex();
    const std::string before = presets.current(voice);
    const bool edited = presets.edited(engine, voice);
    const bool ok = report(state, load(voice));
    if (ok && edited) say(state, "Your changes to “" + before + "” weren't saved. “More…” brings them back.", 10.0);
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
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        // An open menu is what Escape is about; it takes another one to silence the synth.
        if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) ImGui::ClosePopupToLevel(0, false);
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

/// What the preset list can show besides one category.
constexpr int kBrowseAll = -1;
constexpr int kBrowseOwn = -2;

/// A line of a list, with its text in the middle and a note at the right end. Clicking doesn't close the menu.
bool listRow(const Style& s, const std::string& name, bool selected, const std::string& note) {
    const float height = 1.5f * s.px, inset = 0.4f * s.px;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x - 2 * inset;
    ImGui::PushID(name.c_str());
    const bool hit = ImGui::Selectable("##row", selected, ImGuiSelectableFlags_NoAutoClosePopups, ImVec2(0, height));
    ImGui::PopID();
    ui::textAt(s.small, ImVec2(at.x + inset, at.y + (height - s.small->FontSize) * 0.5f), width, 1.f, packColor(s.theme.muted), note);
    const float noteW = note.empty() ? 0.f : 3.f * s.px;
    ui::textAt(ImGui::GetFont(), ImVec2(at.x + inset, at.y + (height - ImGui::GetFontSize()) * 0.5f), width - noteW, 0.f,
               packColor(s.theme.text), name);
    return hit;
}

bool shownIn(const PresetEntry& e, int browse) {
    if (browse == kBrowseAll) return true;
    return browse == kBrowseOwn ? e.own : e.category == browse && e.name != "Init";
}

/// The list of presets: categories on the left, their presets on the right. It stays open after a click, so
/// that sounds can be tried one after the other. Returns the picked name, or an empty one.
std::string presetBrowser(const Style& s, PanelState& state, const PresetStore& presets, int voice) {
    const std::vector<PresetEntry>& all = presets.sounds();
    const PresetEntry& current = all[static_cast<std::size_t>(presets.index(voice))];
    std::string picked;
    ImGui::SetNextItemWidth(13 * s.px);
    const float listW = 14.5f * s.px, sideW = 9.5f * s.px;
    const float room = ImGui::GetMainViewport()->Size.y * 0.7f;
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, FLT_MAX));  // the lists inside set the size
    if (!ImGui::BeginCombo("##preset", presets.current(voice).c_str())) {
        ui::hint("The sound of voice " + std::to_string(voice + 1) + ". Choosing another one leaves the other voices alone.");
        return picked;
    }
    int& browse = state.browseCategory;
    const auto count = [&](int which) {
        return static_cast<int>(std::count_if(all.begin(), all.end(), [&](const PresetEntry& e) { return shownIn(e, which); }));
    };
    const bool opening = ImGui::IsWindowAppearing();
    if (opening && !shownIn(current, browse)) browse = current.name == "Init" ? kBrowseAll : current.category;
    if (count(browse) == 0) browse = kBrowseAll;
    const float height = std::min(room, 12.f * (1.5f * s.px + ImGui::GetStyle().ItemSpacing.y));

    ImGui::BeginChild("categories", ImVec2(sideW, height));
    const auto category = [&](const char* name, int which) {
        const int n = count(which);
        if (n == 0) return;
        if (listRow(s, name, browse == which, std::to_string(n))) browse = which;
    };
    category("All", kBrowseAll);
    for (int i = 0; i < static_cast<int>(kPresetCategories.size()); ++i) category(kPresetCategories[static_cast<std::size_t>(i)], i);
    category("Your own", kBrowseOwn);
    ImGui::EndChild();

    ImGui::SameLine();
    // A list of its own per category, so that each one opens at its top.
    ImGui::PushID(browse);
    ImGui::BeginChild("presets", ImVec2(listW, height), ImGuiChildFlags_None);
    int heading = -1;
    for (const PresetEntry& e : all) {
        if (!shownIn(e, browse)) continue;
        if (browse < 0 && e.name != "Init" && e.category != heading) {
            heading = e.category;
            ImGui::PushFont(s.bold);
            ImGui::TextDisabled("%s", kPresetCategories[static_cast<std::size_t>(heading)]);
            ImGui::PopFont();
        }
        const bool isCurrent = e.name == presets.current(voice);
        if (listRow(s, e.name, isCurrent, e.own && browse != kBrowseOwn ? "yours" : "")) picked = e.name;
        if (isCurrent && opening) ImGui::SetScrollHereY(0.4f);
    }
    ImGui::EndChild();
    ImGui::PopID();
    ImGui::EndCombo();
    return picked;
}

/// A drop-down list of the categories. Returns true when `category` changed.
bool categoryMenu(const Style& s, int& category) {
    static const std::vector<std::string> names(kPresetCategories.begin(), kPresetCategories.end());
    const int picked = ui::pick("##category", names, category, 16 * s.px);
    if (picked < 0 || picked == category) return false;
    category = picked;
    return true;
}

void savePopup(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets) {
    if (!ImGui::BeginPopup("Save as")) return;
    const int voice = engine.voices().selectedIndex();
    ImGui::Text("Save the sound of voice %d as", voice + 1);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enter = nameField(s, "##name", state.nameBuffer);
    const bool taken = presets.isOwn(PresetKind::Sound, state.nameBuffer);
    const bool valid = validPresetName(state.nameBuffer);
    if (taken) ImGui::TextDisabled("You already have a preset with that name.");
    ImGui::TextUnformatted("Category");
    categoryMenu(s, state.saveCategory);
    ImGui::BeginDisabled(!valid);
    if (ui::button(s, taken ? "Replace it" : "Save", true) || (enter && valid && !taken)) {
        if (report(state, presets.save(engine, voice, state.nameBuffer, taken, state.saveCategory),
                   "Saved “" + state.nameBuffer + "”."))
            ImGui::CloseCurrentPopup();
        state.editedCheck = 0.0;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ui::button(s, "Cancel")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

/// Rename and delete, for a preset or a setup that belongs to the user.
void ownFileActions(const Style& s, PanelState& state, PresetStore& presets, PresetKind kind, const std::string& name) {
    ImGui::TextUnformatted("Rename");
    const bool enter = nameField(s, "##rename", state.nameBuffer);
    ImGui::SameLine();
    if (ui::button(s, "Rename") || enter) {
        if (report(state, presets.rename(kind, name, state.nameBuffer), "Renamed.")) ImGui::CloseCurrentPopup();
    }
    if (ImGui::BeginMenu(("Delete “" + name + "”").c_str())) {
        if (ImGui::MenuItem("Yes, delete it")) report(state, presets.remove(kind, name), "Deleted “" + name + "”.");
        ImGui::EndMenu();
    }
}

void managePopup(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets) {
    if (!ImGui::BeginPopup("Manage")) return;
    const int voice = engine.voices().selectedIndex();
    const std::string current = presets.current(voice);
    if (ImGui::MenuItem("Start this voice from scratch (Init)"))
        changePreset(state, engine, presets, [&](int v) { return presets.load(engine, v, "Init"); });
    if (!presets.recoverable(voice).empty() &&
        ImGui::MenuItem(("Bring back your changes to “" + presets.recoverable(voice) + "”").c_str())) {
        presets.recover(engine, voice);
        state.editedCheck = 0.0;
    }
    if (ImGui::MenuItem("Play chords with this sound (uses all 8 voices)")) {
        presets.spreadForChords(engine, voice);
        say(state, "All voices share the keyboard now. “Setups…” brings your other voices back.", 10.0);
    }
    ui::hint("A voice plays one note at a time. This gives every voice the same sound and shares a keyboard's notes among them.");
    ImGui::Separator();
    if (presets.isOwn(PresetKind::Sound, current)) {
        ImGui::TextUnformatted("Category");
        int category = presets.sounds()[static_cast<std::size_t>(presets.index(voice))].category;
        if (categoryMenu(s, category))
            report(state, presets.setCategory(current, category),
                   "Moved to " + std::string(kPresetCategories[static_cast<std::size_t>(category)]) + ".");
        ownFileActions(s, state, presets, PresetKind::Sound, current);
    } else {
        ImGui::TextDisabled("Built-in presets can't be renamed or deleted.");
    }
    ImGui::EndPopup();
}

/// The selected voice's preset. It touches no other voice.
void drawVoicePreset(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets) {
    const int voice = engine.voices().selectedIndex();
    if (state.editedVoice != voice) {
        state.editedVoice = voice;
        state.editedCheck = 0.0;
    }
    const ImVec2 square(em::kRow * s.px, em::kRow * s.px);
    const std::string label = "Voice " + std::to_string(voice + 1) + " plays";
    const float gap = 0.2f * s.px;
    // Everything about this voice stays on one line, next to the tabs if there is room.
    const float buttons = ui::buttonWidth("Save") + ui::buttonWidth("Save as…") + ui::buttonWidth("More…");
    ui::flow(ImGui::CalcTextSize(label.c_str()).x + 2 * square.x + 13 * s.px + 2 * gap + buttons + 4 * ImGui::GetStyle().ItemSpacing.x);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label.c_str());
    ImGui::SameLine();
    if (ui::button(s, "‹", false, square))
        changePreset(state, engine, presets, [&](int v) { return presets.step(engine, v, -1); });
    ui::hint("Previous preset for this voice");
    ImGui::SameLine(0, gap);
    const std::string picked = presetBrowser(s, state, presets, voice);
    if (!picked.empty()) changePreset(state, engine, presets, [&](int v) { return presets.load(engine, v, picked); });
    ImGui::SameLine(0, gap);
    if (ui::button(s, "›", false, square))
        changePreset(state, engine, presets, [&](int v) { return presets.step(engine, v, 1); });
    ui::hint("Next preset for this voice");

    ui::flow(ui::buttonWidth("Save"));
    const std::string current = presets.current(voice);
    const bool own = presets.isOwn(PresetKind::Sound, current);
    const auto askName = [&] {
        state.nameBuffer = current == "Init" ? "" : current;
        state.saveCategory = presets.sounds()[static_cast<std::size_t>(presets.index(voice))].category;
        ImGui::OpenPopup("Save as");
    };
    if (ImGui::GetTime() >= state.editedCheck) {
        state.edited = presets.edited(engine, voice);
        state.editedCheck = ImGui::GetTime() + 0.5;
    }
    if (ui::button(s, "Save", state.edited)) {
        state.editedCheck = 0.0;
        if (own) report(state, presets.save(engine, voice, current, true), "Saved “" + current + "”.");
        else askName();
    }
    ui::hint(std::string(state.edited ? "This voice has changes that aren't saved. " : "") +
             (own ? "Save over this preset." : "Save as a preset of your own."));
    ui::flow(ui::buttonWidth("Save as…"));
    if (ui::button(s, "Save as…")) askName();
    ui::flow(ui::buttonWidth("More…"));
    if (ui::button(s, "More…")) {
        state.nameBuffer = current;
        ImGui::OpenPopup("Manage");
    }
    savePopup(s, state, engine, presets);
    managePopup(s, state, engine, presets);
}

/// Setups replace all voices at once, so they live apart from the presets and say so.
void drawSetups(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets) {
    if (ui::button(s, "Setups…")) {
        state.nameBuffer = presets.currentSetup();
        ImGui::OpenPopup("Setups");
    }
    ui::hint("Load or save all voices together, with the mixer and tempo.");
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + 0.3f * s.px), ImGuiCond_Appearing);
    if (!ImGui::BeginPopup("Setups")) return;
    ImGui::PushFont(s.bold);
    ImGui::TextUnformatted("Load a setup");
    ImGui::PopFont();
    ImGui::TextDisabled("This replaces all voices, the mixer and the tempo.");
    const float rowH = 1.5f * s.px + ImGui::GetStyle().ItemSpacing.y;
    const float height = std::min(ImGui::GetMainViewport()->Size.y * 0.4f, 9.f * rowH);
    std::string picked;
    ImGui::BeginChild("list", ImVec2(24 * s.px, height));
    for (const PresetEntry& e : presets.setups())
        if (listRow(s, e.name, e.name == presets.currentSetup(), e.own ? "yours" : "")) picked = e.name;
    ImGui::EndChild();
    if (!picked.empty()) {
        report(state, presets.loadSetup(engine, picked));
        state.nameBuffer = picked;
        state.editedCheck = 0.0;
    }
    if (presets.canRestoreVoices() && ImGui::MenuItem("Bring back the voices you had before", nullptr, false, true)) {
        presets.restoreVoices(engine);
        state.editedCheck = 0.0;
    }
    if (ImGui::MenuItem("Start over with one empty voice")) {
        presets.clear(engine);
        state.editedCheck = 0.0;
    }
    ImGui::Separator();
    ImGui::TextUnformatted("Save all voices as a setup");
    ImGui::PushID("save");
    nameField(s, "##setup", state.nameBuffer);
    const std::string name = state.nameBuffer;
    const bool taken = presets.isOwn(PresetKind::Setup, name);
    ImGui::SameLine();
    ImGui::BeginDisabled(!validPresetName(name));
    if (ui::button(s, taken ? "Replace it" : "Save")) report(state, presets.saveSetup(engine, name, taken), "Saved the setup “" + name + "”.");
    ImGui::EndDisabled();
    ImGui::PopID();
    if (presets.isOwn(PresetKind::Setup, presets.currentSetup())) {
        ImGui::Separator();
        ownFileActions(s, state, presets, PresetKind::Setup, presets.currentSetup());
    }
    ImGui::EndPopup();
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
    const auto routing = [&](const char* name, Routing r, const char* what) {
        if (ui::button(s, name, engine.voices().routing() == r)) engine.voices().setRouting(r);
        ui::hint(what);
    };
    routing("Voice by channel", Routing::ByChannel, "MIDI channel 1 plays voice 1, channel 2 plays voice 2, and so on.");
    ui::flow(ui::buttonWidth("Next free voice"));
    routing("Next free voice", Routing::RoundRobin, "Each new note takes the next free voice, so one keyboard can play chords.");
    ui::flow(ui::buttonWidth("All voices"));
    routing("All voices", Routing::Layered, "Every voice plays every note, so different sounds stack up into one.");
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

void drawVoiceTabs(const Style& s, AudioEngine& engine, const PresetStore& presets) {
    VoiceManager& voices = engine.voices();
    const ImVec2 size = s.size(9.4f, em::kRow);
    for (int i = 0; i < voices.voiceCount(); ++i) {
        ImGui::PushID(i);
        if (i) ui::flow(size.x);
        const bool selected = voices.selectedIndex() == i;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (ui::button(s, "##tab", selected, size)) voices.setSelected(i);
        const float pad = 0.55f * s.px, textY = at.y + (size.y - ImGui::GetFontSize()) * 0.5f;
        const ImU32 ink = packColor(selected ? s.theme.onAccent : s.theme.text);
        ui::textAt(s.bold, ImVec2(at.x + pad, textY), s.px, 0.f, ink, std::to_string(i + 1));
        ui::textAt(ImGui::GetFont(), ImVec2(at.x + pad + 1.1f * s.px, textY), size.x - 2 * pad - 1.1f * s.px, 0.f, ink, presets.current(i));
        // A light under each tab shows which voices sound.
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        const float level = clampf((linToDb(voices.voice(i).peak()) + 60.f) / 60.f, 0.f, 1.f);
        if (level > 0.f)
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(a.x, b.y + 0.08f * s.px),
                                                      ImVec2(a.x + (b.x - a.x) * level, b.y + 0.24f * s.px),
                                                      packColor(s.theme.modulation), 0.08f * s.px);
        const std::string number = std::to_string(i + 1);
        ui::hint("Voice " + number + " plays “" + presets.current(i) + "”" +
                 (voices.routing() == Routing::ByChannel ? ", and plays MIDI channel " + number + "."
                  : voices.routing() == Routing::Layered ? ", and plays every note along with the others."
                                                         : ", and takes its turn when notes are shared out."));
        ImGui::PopID();
    }
    const ImVec2 square(em::kRow * s.px, em::kRow * s.px);
    ui::flow(2 * square.x);
    ImGui::BeginDisabled(voices.voiceCount() <= 1);
    if (ui::button(s, "−##voices", false, square)) voices.setVoiceCount(voices.voiceCount() - 1);
    ImGui::EndDisabled();
    ui::hint("Remove the last voice. The others stay as they are, and it comes back with its sound when you add it again.");
    ImGui::SameLine(0, 0.2f * s.px);
    ImGui::BeginDisabled(voices.voiceCount() >= kMaxVoices);
    if (ui::button(s, "+##voices", false, square)) {
        voices.setVoiceCount(voices.voiceCount() + 1);
        voices.setSelected(voices.voiceCount() - 1);  // ready to pick its preset
    }
    ImGui::EndDisabled();
    ui::hint("Add a voice, up to eight. The others stay as they are.");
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
    drawSetups(s, state, engine, presets);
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
    drawStatus(s, state, engine, host);
    drawVoiceTabs(s, engine, presets);
    drawVoicePreset(s, state, engine, presets);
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
