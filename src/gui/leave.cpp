// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/leave.h"

#include "gui/preset_menus.h"

#include "imgui_internal.h"

#include <utility>

namespace synth::ui {
namespace {

constexpr const char* kQuestion = "Save first?";

bool writesFiles(const PanelState& state) { return state.exports.job || !state.exports.waiting.empty(); }

void startNewProject(PanelState& state, AudioEngine& engine, PresetStore& presets) {
    engine.clock().setPlaying(false);
    engine.setMuted(false);
    presets.clear(engine);
    state.exports.name.clear();
    state.clearedSteps = {};
    state.songBlock.reset();
    state.soundEditor.open = false;
    state.editedCheck = 0.0;
    say(state, presets.canRestoreTracks() ? "This is a new project. “Setups…” can bring back what you had before." : "This is a new project.", 10.0);
}

void goOn(PanelState& state, AudioEngine& engine, PresetStore& presets) {
    const Leave what = std::exchange(state.leaving, {}).what;
    if (what == Leave::NewProject) startNewProject(state, engine, presets);
    if (what != Leave::Close) return;
    if (!writesFiles(state)) {
        state.quit = true;
        return;
    }
    state.leaving = {Leave::Close, PanelState::Leaving::Step::Write};
    say(state, "Synthia closes when the sound files are written. Close it again to do without them.", 600.0);
}

}  // namespace

void askToLeave(PanelState& state, AudioEngine& engine, PresetStore& presets, Leave what) {
    using Step = PanelState::Leaving::Step;
    if (what == Leave::Close && state.leaving.step == Step::Write) {
        state.leaving = {};
        state.quit = true;
        return;
    }
    state.leaving = {what, Step::Ask};
    if (!presets.unsaved(engine)) goOn(state, engine, presets);
}

void projectSaved(PanelState& state, AudioEngine& engine, PresetStore& presets) {
    presets.markSaved(engine);
    if (state.leaving.step == PanelState::Leaving::Step::Save) goOn(state, engine, presets);
}

void followLeaving(PanelState& state, AudioEngine& engine, PresetStore& presets) {
    // Someone who clicks the window's own button while the question is there has to answer it all the same.
    const bool asked = state.leaving.what == Leave::Close && state.leaving.step == PanelState::Leaving::Step::Ask;
    if (std::exchange(state.closeAsked, false) && !asked) askToLeave(state, engine, presets, Leave::Close);
    if (state.leaving.step != PanelState::Leaving::Step::Write || writesFiles(state)) return;
    state.leaving = {};
    state.quit = true;
}

void drawNewProject(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets) {
    if (button(s, "New Project")) askToLeave(state, engine, presets, Leave::NewProject);
    hint("Start again with one empty track. If there is something that you haven't saved, Synthia asks first.");
    explain(s, "project.new");
}

void drawClose(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets) {
    if (button(s, "Close")) askToLeave(state, engine, presets, Leave::Close);
    hint("Close Synthia. If there is something that you haven't saved, it asks first.");
}

void drawLeaveQuestion(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets) {
    using Step = PanelState::Leaving::Step;
    if (state.leaving.step != Step::Ask) return;
    if (!state.leaving.shown) {
        if (GImGui->OpenPopupStack.Size > 0) ImGui::ClosePopupToLevel(0, false);  // a menu that is open would cover it
        ImGui::OpenPopup(kQuestion);
        state.leaving.shown = true;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(kQuestion, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        state.leaving = {};  // Escape closed it
        return;
    }
    const bool closing = state.leaving.what == Leave::Close;
    ImGui::PushFont(s.bold);
    ImGui::TextUnformatted("Save your project first?");
    ImGui::PopFont();
    ImGui::TextUnformatted(closing ? "You have changes that aren't saved.\nThey are gone when Synthia closes." : "You have changes that aren't saved.\nA new project clears all tracks.");
    ImGui::Spacing();
    if (button(s, "Save first", true)) {
        state.leaving = {state.leaving.what, Step::Save};
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (button(s, "Don't save")) {
        ImGui::CloseCurrentPopup();
        goOn(state, engine, presets);
    }
    ImGui::SameLine();
    if (button(s, "Cancel")) {
        ImGui::CloseCurrentPopup();
        state.leaving = {};
    }
    ImGui::EndPopup();
}

}  // namespace synth::ui
