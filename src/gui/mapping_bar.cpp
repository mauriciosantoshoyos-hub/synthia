// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/mapping_bar.h"

#include "core/files.h"
#include "gui/preset_menus.h"
#include "gui/tracks.h"

#include <algorithm>

namespace synth::ui {
namespace {

std::string nameOf(const Controllers& controllers, const std::string& target) {
    const Target* t = controllers.targets().find(target);
    return t ? t->name : target;
}

/// Assign the control that was just used, or tell what it does if nothing on the panel was chosen.
void listen(PanelState& state, Controllers& controllers) {
    controllers.mapper().listen(true);
    const auto heard = controllers.mapper().takeHeard();
    if (!heard) return;
    if (state.mapTarget.empty()) {
        // A fader keeps sending for a moment after it was assigned. That isn't a question about it.
        if (state.mapHeard && state.mapHeard->port == heard->port && state.mapHeard->input == heard->input) return;
        state.mapHeard = heard;
        const ControlMap* map = controllers.mapOf(heard->port);
        const DeviceControl* control = map ? map->find(heard->input) : nullptr;
        const std::string name = control ? control->name : inputName(heard->input);
        const auto a = map ? map->assignments.find(name) : std::map<std::string, Assignment>::const_iterator{};
        state.mapNote = map && a != map->assignments.end()
                            ? name + " does this: " + nameOf(controllers, a->second.target) + "."
                            : name + " isn't assigned. Click something on the panel first, then use it again.";
        return;
    }
    const auto control = controllers.assign(*heard, state.mapTarget, state.prefs.controllerMaps);
    const Target* t = controllers.targets().find(state.mapTarget);
    if (!control) {
        state.mapNote = "The map couldn't be saved in " + userMapDir().string() + ".";
    } else {
        state.mapNote = "Done: " + *control + " → " + nameOf(controllers, state.mapTarget) + ".";
        if (heard->input.kind == ControlInput::Kind::Note && t && t->kind == Target::Kind::Value)
            state.mapNote += " A button puts it back to its normal value. A fader or knob moves it.";
    }
    state.mapHeard = heard;
    state.mapTarget.clear();
}

/// The chosen control: for one track or for the selected one, and a way to take its assignment off.
void drawChosen(const Style& s, PanelState& state, AudioEngine& engine, Controllers& controllers) {
    const std::string certain = controllers.targets().resolved(state.mapTarget);
    const std::string following = ControlTargets::followingSelection(certain);
    const std::string exact = ControlTargets::forTrack(certain, engine.tracks().selectedIndex());
    if (following != exact && controllers.targets().find(following)) {
        const bool follows = state.mapTarget == following;
        const int number = trackIn(exact)->track + 1, place = (number - 1) % ControlTargets::kBankSize + 1;
        const std::string slot = ControlTargets::forSlot(exact), track = "Track " + std::to_string(number) + " only";
        const std::string either = "Track " + std::to_string(place) + " or " + std::to_string(place + ControlTargets::kBankSize);
        flow(buttonWidth("Selected track") + buttonWidth(track.c_str()) + buttonWidth(either.c_str()) + 0.4f * s.px);
        if (button(s, "Selected track", follows)) state.mapTarget = following;
        hint("The control always works the track that is selected.");
        ImGui::SameLine(0, 0.2f * s.px);
        if (button(s, track.c_str(), state.mapTarget == exact)) state.mapTarget = exact;
        hint("The control always works this track, whichever is selected.");
        ImGui::SameLine(0, 0.2f * s.px);
        if (button(s, either.c_str(), state.mapTarget == slot)) state.mapTarget = slot;
        hint("The control works one of these two, as the switch between tracks 1–8 and 9–16 says. On the Akai APC mini mk2, that is Shift.");
    }
    const std::string controls = controllers.controlsFor(state.mapTarget);
    if (!controls.empty()) {
        const std::string label = "Take off " + controls;
        flow(buttonWidth(label.c_str()));
        if (button(s, label.c_str())) {
            state.mapNote = controllers.unassign(state.mapTarget) ? "Taken off." : "The map couldn't be saved.";
            state.mapTarget.clear();
        }
    }
    flow(buttonWidth("Cancel"));
    if (button(s, "Cancel")) state.mapTarget.clear();
}

void assignmentsPopup(const Style& s, PanelState& state, Controllers& controllers, const std::string& device, const ControlMap& map) {
    if (!ImGui::BeginPopup("assignments")) return;
    const auto change = [&](ControlMap next) {
        if (!controllers.change(next)) state.mapNote = "The map couldn't be saved.";
    };
    ControlMap next = map;
    const auto option = [&](const char* id, const char* label, bool& value) {
        if (toggle(s, id, value)) {
            value = !value;
            change(next);
        }
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
    };
    option("pickup", "Faders wait until they reach the value on the screen", next.pickup);
    option("notes", "Its keys play notes, except those that are assigned", next.playsNotes);
    ImGui::Separator();
    std::string remove;
    const float height = std::min(ImGui::GetMainViewport()->Size.y * 0.5f, 16.f * 1.9f * s.px);
    ImGui::BeginChild("list", ImVec2(32.f * s.px, height));
    for (const DeviceControl& c : map.controls) {
        const auto a = map.assignments.find(c.name);
        if (a == map.assignments.end()) continue;
        ImGui::PushID(c.name.c_str());
        if (button(s, "×", false, s.size(1.5f, 1.5f))) remove = c.name;
        hint("Take this assignment off.");
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(c.name.c_str());
        ImGui::SameLine(11.f * s.px);
        ImGui::TextDisabled("%s", nameOf(controllers, a->second.target).c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (!remove.empty()) {
        next.assignments.erase(remove);
        change(next);
    }
    const MapStore::Entry* entry = controllers.maps().find(map.name);
    if (entry && entry->own && ImGui::BeginMenu("Throw away your changes to this map")) {
        ImGui::TextDisabled("A map that came with Synthia goes back to how it was. One of your own is deleted.");
        if (ImGui::MenuItem("Yes, throw them away")) controllers.restore(device);
        ImGui::EndMenu();
    }
    ImGui::EndPopup();
}

/// One controller: its name, which map it uses, and what is in that map.
void drawDevice(const Style& s, PanelState& state, Controllers& controllers, const std::string& device) {
    MapChoices& choices = state.prefs.controllerMaps;
    const ControlMap* map = controllers.mapOf(device);
    ImGui::PushID(device.c_str());
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(device.c_str());
    std::vector<std::string> items{"Automatic", "No map"};
    for (const MapStore::Entry& e : controllers.maps().maps()) items.push_back(e.map.name + (e.own ? " (yours)" : ""));
    int current = 0;
    if (const auto it = choices.find(device); it != choices.end()) {
        if (it->second == kNoMap) current = 1;
        for (std::size_t i = 0; i < controllers.maps().maps().size(); ++i)
            if (controllers.maps().maps()[i].map.name == it->second) current = static_cast<int>(i) + 2;
    }
    items[0] = current == 0 && map ? "Automatic: " + map->name : "Automatic";
    flow(17.f * s.px);
    const int picked = pick("##map", items, current, 17.f * s.px);
    if (picked == 0) choices.erase(device);
    if (picked == 1) choices[device] = kNoMap;
    if (picked >= 2) choices[device] = controllers.maps().maps()[static_cast<std::size_t>(picked - 2)].map.name;
    if (map) {
        const std::string label = std::to_string(map->assignments.size()) + " assignments…";
        flow(buttonWidth(label.c_str()));
        if (button(s, (label + "###assignments").c_str())) ImGui::OpenPopup("assignments");
        assignmentsPopup(s, state, controllers, device, *map);
    }
    ImGui::PopID();
}

}  // namespace

void drawMappingBar(const Style& s, PanelState& state, AudioEngine& engine, Controllers& controllers, const HostInfo& host) {
    if (!controllers.targets().find(state.mapTarget)) state.mapTarget.clear();
    listen(state, controllers);
    const std::string text = !host.midiProblem.empty()    ? "MIDI isn't available: " + host.midiProblem
                             : controllers.devices().empty() ? "Plug in a MIDI controller. None is connected."
                             : !state.mapTarget.empty()
                                 ? nameOf(controllers, state.mapTarget) + ": now press a button or move a fader on your controller."
                             : !state.mapNote.empty() ? state.mapNote
                                                      : "Click anything outlined on the panel, then use a control on your controller.";
    if (button(s, "Done", true)) {
        state.mapping = false;
        return;
    }
    hint("Leave mapping mode (Escape).");
    ImGui::SameLine();
    ImGui::PushFont(s.bold);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Mapping");
    ImGui::PopFont();
    flow(std::min(ImGui::CalcTextSize(text.c_str()).x, 30.f * s.px));
    ImGui::PushStyleColor(ImGuiCol_Text, state.mapTarget.empty() ? s.theme.text : s.theme.accent);
    ImGui::AlignTextToFramePadding();
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    if (!state.mapTarget.empty()) drawChosen(s, state, engine, controllers);
    for (const std::string& device : controllers.devices()) drawDevice(s, state, controllers, device);
    if (!controllers.devices().empty()) {
        flow(buttonWidth("Read files again"));
        if (button(s, "Read files again")) controllers.reload();
        hint("Your maps are text files in " + userMapDir().string() + ". Click after editing one.");
    }
    for (const std::string& problem : controllers.maps().problems()) ImGui::TextWrapped("%s", problem.c_str());
}

void followControllers(PanelState& state, AudioEngine& engine, PresetStore& presets, Controllers& controllers) {
    controllers.followSelection(engine.tracks().selectedIndex());
    for (const std::string& pressed : controllers.mapper().takePresses()) {
        const std::string id = ControlTargets::forTrack(controllers.targets().resolved(pressed), engine.tracks().selectedIndex());
        if (id == "voices.add") addTrack(state, engine, presets, false);
        else if (id == "voices.add.mic") addTrack(state, engine, presets, true);
        else if (id == "voices.remove") removeTrack(state, engine, presets, engine.tracks().selectedIndex());
        else if (const auto track = trackIn(id); track && track->rest.starts_with("preset."))
            stepPreset(state, engine, presets, track->track, id.ends_with("next") ? 1 : -1);
    }
    if (const auto waiting = controllers.mapper().takeWaiting())
        say(state, waiting->control + " is waiting. Move it " + (waiting->turnUp ? "up" : "down") + " to take over " +
                       waiting->target + ".", 1.5);
}

}  // namespace synth::ui
