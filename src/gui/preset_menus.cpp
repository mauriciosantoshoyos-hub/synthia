// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/preset_menus.h"

#include <algorithm>
#include <array>
#include <cfloat>

namespace synth::ui {

void say(PanelState& state, std::string text, double seconds) {
    state.message = std::move(text);
    state.messageUntil = ImGui::GetTime() + seconds;
}

bool listRow(const Style& s, const std::string& name, bool selected, const std::string& note) {
    const float height = 1.5f * s.px, inset = 0.4f * s.px;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x - 2 * inset;
    ImGui::PushID(name.c_str());
    const bool hit = ImGui::Selectable("##row", selected, ImGuiSelectableFlags_NoAutoClosePopups, ImVec2(0, height));
    ImGui::PopID();
    textAt(s.small, ImVec2(at.x + inset, at.y + (height - s.small->FontSize) * 0.5f), width, 1.f, packColor(s.theme.muted), note);
    const float noteW = note.empty() ? 0.f : 3.f * s.px;
    textAt(ImGui::GetFont(), ImVec2(at.x + inset, at.y + (height - ImGui::GetFontSize()) * 0.5f), width - noteW, 0.f,
               packColor(s.theme.text), name);
    return hit;
}

namespace {

/// Tell the user about a preset action: the reason if it failed, otherwise `success`.
bool report(PanelState& state, PresetResult r, const std::string& success = {}) {
    if (r != PresetResult::Ok) say(state, presetMessage(r), 8.0);
    else if (!success.empty()) say(state, success);
    return r == PresetResult::Ok;
}

/// Load a preset into a voice through `load`. Nothing is lost if the old sound had unsaved changes.
template <typename Fn>
void changePreset(PanelState& state, AudioEngine& engine, PresetStore& presets, int voice, Fn load) {
    const std::string before = presets.current(voice);
    const bool edited = presets.edited(engine, voice), sound = presets.soundEdited(engine, voice);
    const bool ok = report(state, load());
    const bool kept = presets.keptNotes(voice);
    if (ok && (kept ? sound : edited)) say(state, "Your changes to “" + before + "” weren't saved. “More…” brings them back.", 10.0);
    else if (ok && presets.hasOtherNotes(voice))
        say(state, "Your pattern stayed. This preset has one of its own: “More…” can load it.");
    else if (ok && !kept && engine.voices().voice(voice).seq().on() && !engine.clock().playing())
        say(state, "This preset plays a sequence. Press Play or the space bar to hear it.");
    state.editedCheck = 0.0;
}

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

bool shownIn(const PresetEntry& e, int browse) {
    if (browse == kBrowseAll) return true;
    return browse == kBrowseOwn ? e.own : e.category == browse && e.name != "Init";
}

/// The list of presets: categories on the left, their presets on the right. It stays open after a click, so
/// that sounds can be tried one after the other. Returns the picked name, or an empty one.
std::string presetBrowser(const Style& s, PanelState& state, const PresetStore& presets, int voice, float width) {
    const std::vector<PresetEntry>& all = presets.sounds();
    const PresetEntry& current = all[static_cast<std::size_t>(presets.index(voice))];
    std::string picked;
    ImGui::SetNextItemWidth(width);
    const float listW = 14.5f * s.px, sideW = 9.5f * s.px;
    const float room = ImGui::GetMainViewport()->Size.y * 0.7f;
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, FLT_MAX));  // the lists inside set the size
    if (!ImGui::BeginCombo("##preset", presets.current(voice).c_str())) {
        hint("The sound of voice " + std::to_string(voice + 1) + ". Choosing another one keeps your sequencer pattern and leaves the other voices alone.");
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
    const int picked = pick("##category", names, category, 16 * s.px);
    if (picked < 0 || picked == category) return false;
    category = picked;
    return true;
}

void savePopup(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets, int voice) {
    if (!ImGui::BeginPopup("Save as")) return;
    ImGui::Text("Save the sound of voice %d as", voice + 1);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enter = nameField(s, "##name", state.nameBuffer);
    const bool taken = presets.isOwn(PresetKind::Sound, state.nameBuffer);
    const bool valid = validPresetName(state.nameBuffer);
    if (taken) ImGui::TextDisabled("You already have a preset with that name.");
    ImGui::TextUnformatted("Category");
    categoryMenu(s, state.saveCategory);
    ImGui::BeginDisabled(!valid);
    if (button(s, taken ? "Replace it" : "Save", true) || (enter && valid && !taken)) {
        if (report(state, presets.save(engine, voice, state.nameBuffer, taken, state.saveCategory),
                   "Saved “" + state.nameBuffer + "”."))
            ImGui::CloseCurrentPopup();
        state.editedCheck = 0.0;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (button(s, "Cancel")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

/// Rename and delete, for a preset or a setup that belongs to the user.
void ownFileActions(const Style& s, PanelState& state, PresetStore& presets, PresetKind kind, const std::string& name) {
    ImGui::TextUnformatted("Rename");
    const bool enter = nameField(s, "##rename", state.nameBuffer);
    ImGui::SameLine();
    if (button(s, "Rename") || enter) {
        if (report(state, presets.rename(kind, name, state.nameBuffer), "Renamed.")) ImGui::CloseCurrentPopup();
    }
    if (ImGui::BeginMenu(("Delete “" + name + "”").c_str())) {
        if (ImGui::MenuItem("Yes, delete it")) report(state, presets.remove(kind, name), "Deleted “" + name + "”.");
        ImGui::EndMenu();
    }
}

/// Everything else about a voice's preset. Returns true when the user wants to save it under a new name.
bool managePopup(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets, int voice) {
    bool askSaveAs = false;
    if (!ImGui::BeginPopup("Manage")) return askSaveAs;
    if (ImGui::MenuItem("Save as…")) askSaveAs = true;
    const std::string current = presets.current(voice);
    if (ImGui::MenuItem("Start this voice from scratch (Init)"))
        changePreset(state, engine, presets, voice, [&] { return presets.load(engine, voice, "Init", true); });
    hint("Resets the sound, the sequencer and the arpeggiator.");
    if (ImGui::MenuItem("Load this preset's own pattern and arpeggiator")) {
        report(state, presets.loadNotes(engine, voice), "Loaded. “More…” brings your pattern back.");
        state.editedCheck = 0.0;
    }
    hint("Choosing a preset changes the sound and keeps your pattern. This takes the preset's pattern after all.");
    if (!presets.recoverable(voice).empty() &&
        ImGui::MenuItem(("Bring back your changes to “" + presets.recoverable(voice) + "”").c_str())) {
        presets.recover(engine, voice);
        state.editedCheck = 0.0;
    }
    if (ImGui::MenuItem("Play chords with this sound (uses all 8 voices)")) {
        presets.spreadForChords(engine, voice);
        say(state, "All voices share the keyboard now. “Setups…” brings your other voices back.", 10.0);
    }
    hint("A voice plays one note at a time. This gives every voice the same sound and shares a keyboard's notes among them.");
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
    return askSaveAs;
}

}  // namespace

void stepPreset(PanelState& state, AudioEngine& engine, PresetStore& presets, int voice, int direction) {
    changePreset(state, engine, presets, voice, [&] { return presets.step(engine, voice, direction); });
}

void drawVoicePreset(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets, int voice, float menuWidth) {
    const ImVec2 square(em::kRow * s.px, em::kRow * s.px);
    const float gap = 0.2f * s.px;
    const std::string target = "voice" + std::to_string(voice + 1) + ".preset.";
    if (button(s, "‹", false, square)) stepPreset(state, engine, presets, voice, -1);
    hint("Previous preset for this voice");
    mappable(s, target + "previous");
    ImGui::SameLine(0, gap);
    const std::string picked = presetBrowser(s, state, presets, voice, menuWidth);
    if (!picked.empty()) changePreset(state, engine, presets, voice, [&] { return presets.load(engine, voice, picked); });
    ImGui::SameLine(0, gap);
    if (button(s, "›", false, square)) stepPreset(state, engine, presets, voice, 1);
    hint("Next preset for this voice");
    mappable(s, target + "next");

    ImGui::SameLine(0, gap);
    const std::string current = presets.current(voice);
    const bool own = presets.isOwn(PresetKind::Sound, current);
    const bool edited = state.edited[static_cast<std::size_t>(voice)];
    bool askName = false;
    if (button(s, "Save", edited)) {
        state.editedCheck = 0.0;
        if (own) report(state, presets.save(engine, voice, current, true), "Saved “" + current + "”.");
        else askName = true;
    }
    hint(std::string(edited ? "This voice has changes that aren't saved. " : "") +
         (own ? "Save over this preset." : "Save as a preset of your own."));
    ImGui::SameLine(0, gap);
    if (button(s, "More…")) {
        state.nameBuffer = current;
        ImGui::OpenPopup("Manage");
    }
    hint("Save as, rename, delete, start from scratch, or play chords.");
    askName |= managePopup(s, state, engine, presets, voice);
    if (askName) {
        state.nameBuffer = current == "Init" ? "" : current;
        state.saveCategory = presets.sounds()[static_cast<std::size_t>(presets.index(voice))].category;
        ImGui::OpenPopup("Save as");
    }
    savePopup(s, state, engine, presets, voice);
}

void drawSetups(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets) {
    if (button(s, "Setups…")) {
        state.nameBuffer = presets.currentSetup();
        ImGui::OpenPopup("Setups");
    }
    hint("Load or save all voices together, with the mixer and tempo.");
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
        if (report(state, presets.loadSetup(engine, picked))) engine.clock().restart();  // setups are made to be heard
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
    if (button(s, taken ? "Replace it" : "Save")) report(state, presets.saveSetup(engine, name, taken), "Saved the setup “" + name + "”.");
    ImGui::EndDisabled();
    ImGui::PopID();
    if (presets.isOwn(PresetKind::Setup, presets.currentSetup())) {
        ImGui::Separator();
        ownFileActions(s, state, presets, PresetKind::Setup, presets.currentSetup());
    }
    ImGui::EndPopup();
}

}  // namespace synth::ui
