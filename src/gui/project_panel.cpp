// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/project_panel.h"

#include "core/files.h"
#include "gui/leave.h"
#include "gui/preset_menus.h"
#include "gui/tape_panel.h"
#include "tape/recorder.h"

#include <algorithm>
#include <cmath>
#include <ctime>

namespace synth::ui {
namespace {
namespace fs = std::filesystem;

/// Where exports go: a folder for projects and one for tracks.
fs::path exportFolder(const UiPrefs& p, const char* kind) { return recordFolder({true, false, p.exportBits, p.exportFolder}) / kind; }
fs::path projectsIn(const UiPrefs& p) { return exportFolder(p, "Projects"); }
fs::path tracksIn(const UiPrefs& p) { return exportFolder(p, "Tracks"); }

/// Return a typed path with ~/ replaced by the home folder.
fs::path typedPath(const std::string& text) {
    const auto first = text.find_first_not_of(' '), last = text.find_last_not_of(' ');
    if (first == std::string::npos) return {};
    const std::string path = text.substr(first, last - first + 1);
    return path.starts_with("~/") ? homeDir() / path.substr(2) : fs::path(path);
}

/// Return a path the way people write it.
std::string shortPath(const fs::path& path) {
    const std::string text = path.string();
#ifdef _WIN32
    return text;  // nobody knows ~ there
#else
    const std::string home = homeDir().string() + "/";
    return text.starts_with(home) ? "~/" + text.substr(home.size()) : text;
#endif
}

/// Return " Track 2" or " Tracks 2, 3", followed by what fits, or nothing if there are none.
std::string aboutTracks(const TrackSet& tracks, const std::string& one, const std::string& several) {
    std::string list;
    for (std::size_t v = 0; v < tracks.size(); ++v)
        if (tracks[v]) list += (list.empty() ? "" : ", ") + std::to_string(v + 1);
    if (list.empty()) return {};
    return std::count(tracks.begin(), tracks.end(), true) == 1 ? " Track " + list + one : " Tracks " + list + several;
}

/// Tell which tracks have nothing that could be turned into files. Empty if there are none.
std::string silentTracks(const std::vector<BouncePass>& passes, int count) {
    TrackSet silent{};
    for (std::size_t v = 0; v < static_cast<std::size_t>(count); ++v)
        silent[v] = std::none_of(passes.begin(), passes.end(), [&](const BouncePass& p) { return p.tracks[v]; });
    return aboutTracks(silent, " has nothing to play, so only its settings were saved.", " have nothing to play, so only their settings were saved.");
}

/// Tell when takes that a file names couldn't be read. Empty if all are there.
std::string missingTakes(const std::string& text, const Takes& takes) {
    const std::vector<TakeNote> named = takesIn(text);
    const auto missing = std::count_if(named.begin(), named.end(), [&](const TakeNote& n) { return !takes.count(n.id); });
    if (missing == 0) return {};
    return " " + std::to_string(missing) + (missing == 1 ? " take" : " takes") + " from the microphone couldn't be found in its folder “takes”.";
}

/// The maps that a project needs: the user's own, and those that are in use.
NamedTexts mapsToSave(const Controllers& controllers) {
    NamedTexts out;
    for (const MapStore::Entry& e : controllers.maps().maps())
        if (e.own) out[e.map.name] = dumpControlMap(e.map);
    for (const std::string& device : controllers.devices())
        if (const ControlMap* map = controllers.mapOf(device)) out[map->name] = dumpControlMap(*map);
    return out;
}

void saveProject(PanelState& state, AudioEngine& engine, PresetStore& presets, const Controllers& controllers, const std::string& name) {
    const UiPrefs& p = state.prefs;
    ExportPlan plan = planProject(engine, presets, newExportFolder(projectsIn(p), std::time(nullptr), name), p.exportSound, p.exportBits);
    if (!writeProject(engine, presets, name, plan, dumpUiPrefs(p), mapsToSave(controllers))) {
        say(state, "The project couldn't be saved in " + shortPath(plan.folder) + ". Is there room, and may you write there?", 12.0);
        return;
    }
    const std::string note = silentTracks(plan.passes, engine.tracks().trackCount());
    say(state, "Saved “" + name + "” in " + shortPath(plan.folder) + "." + note, 10.0);
    if (!plan.passes.empty()) state.exports.waiting.emplace_back(std::move(plan), note);
    projectSaved(state, engine, presets);
}

void importProject(PanelState& state, AudioEngine& engine, PresetStore& presets, Controllers& controllers, const fs::path& path) {
    const auto folder = projectFolder(path);
    const auto project = folder ? readProject(*folder) : std::nullopt;
    const Takes takes = project ? readTakes(*folder, project->setup) : Takes{};
    if (!project || !openProject(engine, presets, *project, takes)) {
        say(state, "That isn't a Synthia project. Choose a folder with a project.json in it.", 10.0);
        return;
    }
    const ProjectExtras extras = readExtras(*folder);
    std::string problem;
    for (const std::string& text : extras.maps)
        if (const auto map = parseControlMap(text, problem)) controllers.add(*map);
    state.exports.before = state.prefs;
    state.exports.replacements = presets.replacements();
    if (extras.settings) state.prefs = withProjectSettings(state.prefs, parseUiPrefs(*extras.settings));
    state.exports.name = project->name;
    state.clearedSteps = {};
    state.songBlock.reset();
    state.editedCheck = 0.0;
    say(state, "Opened “" + project->name + "”. Import Project can bring back what you had before." + missingTakes(project->setup, takes), 10.0);
}

void importTrack(PanelState& state, AudioEngine& engine, PresetStore& presets, const fs::path& path) {
    if (engine.tracks().trackCount() >= kMaxTracks) {
        say(state, "All " + std::to_string(kMaxTracks) + " tracks are in use. Remove one first.", 8.0);
        return;
    }
    const auto file = trackFile(path);
    const auto track = file ? parseTrackFile(readTextFile(*file).value_or("")) : std::nullopt;
    const Takes takes = track ? readTakes(*file, track->track) : Takes{};
    if (!track || !openTrack(engine, presets, *track, takes)) {
        say(state, "That isn't an exported track. Choose the folder that Export Track made, or the .json file in it.", 10.0);
        return;
    }
    const int added = engine.tracks().selectedIndex();
    state.clearedSteps[static_cast<std::size_t>(added)].clear();
    state.editedCheck = 0.0;
    say(state, "Added “" + presets.shownName(engine, added) + "” as track " + std::to_string(added + 1) + "." + missingTakes(track->track, takes), 8.0);
}

void savePopup(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets, const Controllers& controllers) {
    if (!ImGui::BeginPopup("Save Project")) return;
    PanelState::Exports& x = state.exports;
    UiPrefs& p = state.prefs;
    const float column = 6.5f * s.px, field = std::min(24.f * s.px, ImGui::GetMainViewport()->Size.x - column - 3.f * s.px);
    const auto label = [&](const char* text) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(text);
        ImGui::SameLine(column);
    };
    ImGui::PushFont(s.bold);
    ImGui::TextUnformatted("Save everything into a new folder");
    ImGui::PopFont();
    label("Name");
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    textField("##name", "My song", x.name, field);
    const bool enter = ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Enter, false);
    // The field takes the first Escape for itself, but it has the focus only because the menu gave it to it.
    if (ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
    label("Sound files");
    if (toggle(s, "sound", p.exportSound)) p.exportSound = !p.exportSound;
    ImGui::SameLine();
    const ExportPlan plan = planProject(engine, presets, {}, true, p.exportBits);
    const double bytes = bounceBytes(plan.passes, engine.clock().bpm(), engine.sampleRate(), p.exportBits);
    if (plan.passes.empty()) ImGui::TextDisabled("There is no loop or pattern to turn into sound yet.");
    else if (p.exportSound) ImGui::TextDisabled("WAV of each track and of the mix, about %.0f MB", std::max(1.0, bytes / 1.0e6));
    else ImGui::TextDisabled("Off: MIDI and settings only");
    if (p.exportSound) {
        label("Quality");
        qualityButtons(s, p.exportBits);
        if (p.exportBits != 32) {
            ImGui::SetCursorPosX(column);
            ImGui::TextDisabled("Loud tracks may distort. 32-bit float can't.");
        }
    }
    label("Folder");
    textField("##folder", shortPath(userRecordingDir()).c_str(), p.exportFolder, field);
    hint("Projects go into a folder “Projects” in here, and exported tracks into “Tracks”. Empty means the folder shown here. ~/ is your home folder.");
    ImGui::SetCursorPosX(column);
    if (button(s, "Open the folder")) state.openFolder = projectsIn(p).string();
    ImGui::Spacing();
    if (button(s, "Save Project", true) || enter) {
        const auto typed = x.name.find_last_not_of(' ');
        x.name = typed == std::string::npos ? "My song" : x.name.substr(0, typed + 1);
        saveProject(state, engine, presets, controllers, x.name);
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (button(s, "Cancel")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

/// A list of exports, and a field for one that is somewhere else. Returns what was chosen, or an empty path.
fs::path chooseExport(const Style& s, PanelState& state, const char* none, const char* example) {
    PanelState::Exports& x = state.exports;
    fs::path chosen;
    const float rowH = 1.5f * s.px + ImGui::GetStyle().ItemSpacing.y;
    const float rows = static_cast<float>(std::clamp<std::size_t>(x.found.size(), 1, 9));
    const float width = std::min(30.f * s.px, ImGui::GetMainViewport()->Size.x - 3.f * s.px);
    ImGui::BeginChild("list", ImVec2(width, std::min(ImGui::GetMainViewport()->Size.y * 0.4f, rows * rowH)));
    for (const ExportEntry& e : x.found)
        if (listRow(s, e.name, false, "")) chosen = e.path;
    if (x.found.empty()) ImGui::TextDisabled("%s", none);
    ImGui::EndChild();
    ImGui::Separator();
    ImGui::TextUnformatted("From somewhere else");
    textField("##path", example, x.path, width - buttonWidth("Import") - ImGui::GetStyle().ItemSpacing.x);
    hint("Type or paste where it is. You can also drop it on the window.");
    ImGui::SameLine();
    ImGui::BeginDisabled(typedPath(x.path).empty());
    if (button(s, "Import")) chosen = typedPath(x.path);
    ImGui::EndDisabled();
    return chosen;
}

void placeBelowButton(const Style& s) {
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + 0.3f * s.px), ImGuiCond_Appearing);
}

void importPopup(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets, Controllers& controllers) {
    if (!ImGui::BeginPopup("Import Project")) return;
    ImGui::PushFont(s.bold);
    ImGui::TextUnformatted("Open a project");
    ImGui::PopFont();
    ImGui::TextDisabled("This replaces everything that is open. You can bring it back here.");
    const fs::path chosen = chooseExport(s, state, "No projects here yet. Save Project makes one.", "~/Music/a project's folder");
    if (!chosen.empty()) {
        importProject(state, engine, presets, controllers, chosen);
        ImGui::CloseCurrentPopup();
    }
    if (presets.canRestoreTracks()) {
        ImGui::Separator();
        if (ImGui::MenuItem("Bring back the tracks you had before")) bringTracksBack(state, engine, presets);
    }
    ImGui::EndPopup();
}

}  // namespace

void drawProjects(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets, Controllers& controllers) {
    PanelState::Exports& x = state.exports;
    drawNewProject(s, state, engine, presets);
    flow(buttonWidth("Save Project"));
    PanelState::Leaving& leaving = state.leaving;
    const bool saveFirst = leaving.step == PanelState::Leaving::Step::Save && !leaving.shown;
    if (button(s, "Save Project") || saveFirst) {
        leaving.shown = leaving.shown || saveFirst;
        if (x.name.empty()) x.name = presets.currentSetup();
        ImGui::OpenPopup("Save Project");
    }
    hint("Save everything into one folder: a file that brings it all back, and MIDI and WAV files of each track and of the mix.");
    explain(s, "project.save");
    placeBelowButton(s);
    savePopup(s, state, engine, presets, controllers);
    // Without saving, nothing goes on by itself either.
    if (leaving.step == PanelState::Leaving::Step::Save && !ImGui::IsPopupOpen("Save Project")) leaving = {};
    flow(buttonWidth("Import Project"));
    if (button(s, "Import Project")) {
        x.found = listProjects(projectsIn(state.prefs));
        x.path.clear();
        ImGui::OpenPopup("Import Project");
    }
    hint("Open a saved project, with all its tracks, loops, patterns, sounds, the song and the mixer.");
    explain(s, "project.import");
    placeBelowButton(s);
    importPopup(s, state, engine, presets, controllers);
}

void drawExportProgress(const Style& s, PanelState& state) {
    PanelState::Exports& x = state.exports;
    if (!x.job) return;
    const std::string text = "Writing sound files " + std::to_string(std::lround(x.job->progress() * 100.f)) + "%";
    // As wide as it gets, so that nothing moves while it counts.
    const float width = ImGui::CalcTextSize("Writing sound files 100%").x;
    flow(width + buttonWidth("Cancel") + ImGui::GetStyle().ItemSpacing.x);
    ImGui::AlignTextToFramePadding();
    const float at = ImGui::GetCursorPosX();
    ImGui::TextUnformatted(text.c_str());
    hint("You can go on playing. The project itself is saved already.\n" + shortPath(x.job->folder()));
    ImGui::SameLine(at + width + ImGui::GetStyle().ItemSpacing.x);
    if (button(s, "Cancel")) {
        x.waiting.clear();
        x.job->cancel();
    }
    hint("Do without the rest of the sound files. The project can still be opened.");
}

void followExports(PanelState& state, AudioEngine& engine, PresetStore& presets, Controllers& controllers) {
    PanelState::Exports& x = state.exports;
    if (const auto result = x.job ? x.job->result() : std::nullopt) {
        const std::string where = shortPath(x.job->folder());
        const std::string clipped = aboutTracks(result->clipped, " was too loud for its file and is distorted there. 32-bit float files can't clip.",
                                                " were too loud for their files and are distorted there. 32-bit float files can't clip.");
        switch (result->result) {
            case BounceResult::Ok: say(state, "All files are in " + where + "." + x.note + clipped, clipped.empty() ? 10.0 : 20.0); break;
            case BounceResult::Cancelled: say(state, "Stopped. The settings are saved in " + where + ", but not all sound files."); break;
            case BounceResult::WriteFailed: say(state, "The settings are saved, but not all sound files could be written to " + where + ". Is the disk full?", 15.0); break;
        }
        x.job.reset();
    }
    if (!x.job && !x.waiting.empty()) {
        x.job = std::make_shared<ExportJob>(std::move(x.waiting.front().first));
        x.note = std::move(x.waiting.front().second);
        x.waiting.pop_front();
    }
    if (state.droppedPath.empty()) return;
    const fs::path dropped = std::exchange(state.droppedPath, {});
    if (trackFile(dropped)) importTrack(state, engine, presets, dropped);
    else importProject(state, engine, presets, controllers, dropped);
}

void exportTrack(PanelState& state, AudioEngine& engine, const PresetStore& presets, int track) {
    const UiPrefs& p = state.prefs;
    const fs::path folder = newExportFolder(tracksIn(p), std::time(nullptr), presets.shownName(engine, track));
    ExportPlan plan = planTrack(engine, presets, track, folder, p.exportSound, p.exportBits);
    if (!writeTrack(engine, presets, track, plan)) {
        say(state, "The track couldn't be saved in " + shortPath(folder) + ". Is there room, and may you write there?", 12.0);
        return;
    }
    say(state, "Exported track " + std::to_string(track + 1) + " to " + shortPath(folder) + "." +
                   (plan.passes.empty() ? " It has nothing to play, so only its settings were saved." : ""), 10.0);
    if (!plan.passes.empty()) state.exports.waiting.emplace_back(std::move(plan), "");
}

void drawTrackImport(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets) {
    const bool full = engine.tracks().trackCount() >= kMaxTracks;
    ImGui::BeginDisabled(full);
    if (button(s, "Import Track…")) {
        state.exports.found = listTracks(tracksIn(state.prefs));
        state.exports.path.clear();
        ImGui::OpenPopup("Import Track");
    }
    ImGui::EndDisabled();
    hint(full ? "All " + std::to_string(kMaxTracks) + " tracks are in use. Remove one first." : "Add a track that Export Track saved. The others stay as they are.");
    explain(s, "track.import");
    placeBelowButton(s);
    if (!ImGui::BeginPopup("Import Track")) return;
    ImGui::PushFont(s.bold);
    ImGui::TextUnformatted("Add an exported track");
    ImGui::PopFont();
    ImGui::TextDisabled("It comes after the others, which stay as they are.");
    const fs::path chosen = chooseExport(s, state, "No tracks here yet. Export Track makes one.", "The folder or its .json file");
    if (!chosen.empty()) {
        importTrack(state, engine, presets, chosen);
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void bringTracksBack(PanelState& state, AudioEngine& engine, PresetStore& presets) {
    PanelState::Exports& x = state.exports;
    const bool withSettings = x.before && x.replacements == presets.replacements();
    presets.restoreTracks(engine);
    if (withSettings) {
        const UiPrefs now = state.prefs;
        state.prefs.mixRecording.bits = x.before->mixRecording.bits;
        state.prefs.trackRecording = x.before->trackRecording;
        state.prefs.controllerMaps = x.before->controllerMaps;
        x.before = now;  // bringing back works both ways
        x.replacements = presets.replacements();
    }
    state.clearedSteps = {};
    state.songBlock.reset();
    state.editedCheck = 0.0;
}

}  // namespace synth::ui
