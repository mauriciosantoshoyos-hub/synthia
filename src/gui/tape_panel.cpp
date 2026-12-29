// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/tape_panel.h"

#include "core/files.h"
#include "gui/preset_menus.h"
#include "gui/sound_editor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>

namespace synth::ui {
namespace {
namespace fs = std::filesystem;

std::string timeText(double seconds) {
    const int all = static_cast<int>(std::max(0.0, seconds));
    char text[32];
    std::snprintf(text, sizeof text, "%d:%02d", all / 60, all % 60);
    return text;
}

/// Quality and folder: the same for the mix and for a track.
void formatFields(const Style& s, PanelState& state, RecordFormat& f, bool withQuality) {
    const float column = 5.5f * s.px;
    if (withQuality) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Quality");
        ImGui::SameLine(column);
        qualityButtons(s, f.bits);
        const double perMinute = 60.0 * state.prefs.sampleRate * 2 * f.bits / 8 / 1.0e6;
        ImGui::SetCursorPosX(column);
        ImGui::TextDisabled("%g kHz (change it in Settings), about %.0f MB per minute", state.prefs.sampleRate / 1000.0, perMinute);
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Folder");
    ImGui::SameLine(column);
    textField("##folder", userRecordingDir().string().c_str(), f.folder, 24.f * s.px);
    hint("Where the files go. Empty means the folder shown here. ~/ is your home folder.");
    ImGui::SetCursorPosX(column);
    if (button(s, "Open it")) state.openFolder = recordFolder(f).string();
    hint(recordFolder(f).string());
    ImGui::SameLine();
    ImGui::BeginDisabled(f.folder.empty());
    if (button(s, "Usual folder")) f.folder.clear();
    ImGui::EndDisabled();
}

/// Put the notes of a file into a track's loop.
void loadNotes(PanelState& state, AudioEngine& engine, int track, const Recording& file) {
    std::ifstream in(file.path, std::ios::binary);
    const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto notes = readMidiNotes({reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()});
    if (!notes || notes->notes.empty()) {
        say(state, file.name + " has no notes that can be used.", 8.0);
        return;
    }
    const FittedLoop fitted = fitLoop(*notes);
    Looper& loop = engine.tracks().track(track).looper();
    loop.setParam(Looper::PBars, static_cast<float>(fitted.bars));
    loop.setNotes(fitted.notes);
    engine.loop(track, true);
    say(state, "Track " + std::to_string(track + 1) + " plays the notes of " + file.name + " with its own sound." +
                   (fitted.notes.size() < notes->notes.size() ? " A loop holds 64 bars and 2048 notes, so the rest was left out." : ""), 8.0);
}

/// Draw how loud the recording is over time, with a line where it plays. A click goes there.
void picture(const Style& s, PanelState& state, Recorder& tape, ImVec2 size) {
    const Theme& t = s.theme;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + size.x, p.y + size.y);
    const bool recording = tape.recordingMix();
    ImGui::InvisibleButton("picture", size);
    if (ImGui::IsItemClicked() && !recording && tape.length() > 0.0) tape.seek((ImGui::GetMousePos().x - p.x) / size.x);
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !recording && tape.length() > 0.0) editMix(state);
    hint(recording ? "Recording the full mix." : tape.length() > 0.0 ? "Click to play from another place. Double-click to edit." : "Press Record to record everything you hear.");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, q, packColor(t.graph), 0.25f * s.px);
    const float middle = p.y + 0.5f * size.y, step = std::max(2.f, std::floor(0.2f * s.px));
    const std::vector<float> levels = tape.picture(static_cast<int>(size.x / step));
    const ImU32 ink = packColor(recording ? t.record : t.signal, 0.85f);
    bool any = false;
    for (std::size_t i = 0; i < levels.size(); ++i) {
        // Quiet passages would be a flat line without the root.
        const float h = 0.46f * size.y * std::sqrt(levels[i]);
        any = any || h > 0.5f;
        const float x = p.x + step * static_cast<float>(i);
        if (h > 0.25f) dl->AddRectFilled(ImVec2(x, middle - h), ImVec2(x + step - 1.f, middle + h), ink);
    }
    if (!any)
        textAt(s.small, ImVec2(p.x + 0.5f * s.px, middle - 0.5f * s.small->FontSize), size.x - s.px, 0.f, packColor(t.muted),
               recording ? "Recording…" : tape.length() > 0.0 ? "Silence" : "No recording yet");
    if (!recording && tape.length() > 0.0) {
        const float x = p.x + size.x * std::min(1.f, static_cast<float>(tape.position() / tape.length()));
        dl->AddLine(ImVec2(x, p.y), ImVec2(x, q.y), packColor(t.accent), std::max(1.5f, 0.12f * s.px));
    }
    if (recording) dl->AddRect(p, q, packColor(t.record), 0.25f * s.px, 0, std::max(1.5f, 0.1f * s.px));
}

/// Rename keeps the time in front, so that recordings stay in order.
void rename(PanelState& state, Recorder& tape, const fs::path& path) {
    const std::string stamp = path.stem().string().substr(0, 18);
    const std::string wanted = recordingName(0, state.nameBuffer).substr(18);
    const fs::path to = path.parent_path() / (stamp + wanted + path.extension().string());
    std::error_code ec;
    if (fs::exists(to, ec)) {
        say(state, "There is a recording with that name already.", 8.0);
        return;
    }
    fs::rename(path, to, ec);
    if (ec) {
        say(state, "It couldn't be renamed.", 8.0);
        return;
    }
    tape.choose(to);
    state.recordingsCount = -1;
    ImGui::CloseCurrentPopup();
}

void refreshList(PanelState& state, const Recorder& tape) {
    const std::string folder = recordFolder(state.prefs.mixRecording).string();
    if (state.recordingsCount == tape.filesWritten() && state.recordingsFrom == folder) return;
    state.recordings = listRecordings(folder, ".wav");
    state.recordingsFrom = folder;
    state.recordingsCount = tape.filesWritten();
}

void morePopup(const Style& s, PanelState& state, Recorder& tape) {
    if (!ImGui::BeginPopup("tape more")) return;
    refreshList(state, tape);
    if (ImGui::BeginMenu("Play another recording", !state.recordings.empty())) {
        for (const Recording& r : state.recordings)
            if (ImGui::MenuItem(r.name.c_str(), nullptr, r.path == tape.chosen())) tape.choose(r.path);
        ImGui::EndMenu();
    }
    const fs::path path = tape.chosen();
    if (!path.empty()) {
        ImGui::Separator();
        ImGui::TextDisabled("%s", path.filename().string().c_str());
        textField("##name", "New name", state.nameBuffer, 14.f * s.px);
        ImGui::SameLine();
        ImGui::BeginDisabled(tape.edited());
        if (button(s, "Rename")) rename(state, tape, path);
        ImGui::EndDisabled();
        if (tape.edited()) hint("It has edits that are not saved yet. Save them in the editor, or undo them there.");
        if (ImGui::BeginMenu("Delete this recording")) {
            if (ImGui::MenuItem("Yes, delete it")) {
                std::error_code ec;
                tape.dropEdits();
                fs::remove(path, ec);
                say(state, ec ? "It couldn't be deleted." : "Deleted " + path.filename().string() + ".");
                state.recordingsCount = -1;
                refreshList(state, tape);
                if (!state.recordings.empty()) tape.choose(state.recordings.front().path);
                else tape.eject();
            }
            ImGui::EndMenu();
        }
    }
    ImGui::Separator();
    formatFields(s, state, state.prefs.mixRecording, true);
    ImGui::EndPopup();
}

/// Record, play, back to the start, and the time.
void buttons(const Style& s, AudioEngine& engine, Recorder& tape) {
    const float gap = 0.2f * s.px;
    const bool recording = tape.recordingMix(), playing = tape.playing();
    if (litButton(s, recording ? "■ Stop##mix" : "● Record##mix", recording, s.theme.record, s.theme.onRecord, s.size(6.2f, em::kRow)))
        tape.recordMix(!recording);
    hint(recording ? "Stop. The file is finished already." : "Record everything you hear into a WAV file, with all sounds and effects baked in. The click is left out.");
    mappable(s, "mix.record");
    ImGui::SameLine(0, gap);
    ImGui::BeginDisabled(!recording && tape.length() <= 0.0);
    if (button(s, playing ? "■ Stop##tape" : "▶ Play##tape", playing, s.size(5.2f, em::kRow))) engine.playRecording(!playing);
    hint(recording ? "Stop recording and listen to it." : playing ? "Stop here." : "Play the recording. Loops and sequencers stop; you can play along on your keyboard.");
    mappable(s, "mix.play");
    ImGui::SameLine(0, gap);
    if (button(s, "«##tape", false, s.size(em::kRow, em::kRow))) tape.seek(0.0);
    hint("Back to the start.");
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    const std::string time = recording ? timeText(tape.mixSeconds()) : timeText(tape.position()) + " / " + timeText(tape.length());
    if (recording) ImGui::PushStyleColor(ImGuiCol_Text, s.theme.record);
    ImGui::TextUnformatted(time.c_str());
    if (recording) ImGui::PopStyleColor();
}

/// Whether the recording that is chosen has edits that aren't in a file, the button shows it.
void editButton(const Style& s, PanelState& state, Recorder& tape) {
    ImGui::BeginDisabled(tape.recordingMix() || tape.length() <= 0.0);
    if (button(s, "Edit", tape.edited())) editMix(state);
    ImGui::EndDisabled();
    hint(tape.edited() ? "It is edited, and the edits are not in a file yet. Click to go on or to save them." : "Cut, silence, fade, make louder and more. The file itself stays as it is.");
    explain(s, "edit");
}

void moreButton(const Style& s, PanelState& state, Recorder& tape) {
    ImGui::BeginDisabled(tape.recordingMix());
    if (button(s, "Files and quality…")) {
        state.nameBuffer.clear();
        ImGui::OpenPopup("tape more");
    }
    ImGui::EndDisabled();
    hint("Other recordings, rename, delete, quality and folder.");
    explain(s, "mix.files");
    morePopup(s, state, tape);
}

}  // namespace

void qualityButtons(const Style& s, int& bits) {
    for (const auto& [value, name, what] :
         {std::tuple{16, "16-bit", "Small files, as on a CD."}, std::tuple{24, "24-bit", "Best for most uses."},
          std::tuple{32, "32-bit float", "The exact sound, which can't clip. For more work in another program."}}) {
        if (value != 16) ImGui::SameLine();
        if (button(s, name, bits == value)) bits = value;
        hint(what);
    }
}

void followRecorder(PanelState& state, AudioEngine& engine, const PresetStore& presets) {
    Recorder* tape = engine.recorder();
    if (!tape) return;
    tape->setMixFormat(state.prefs.mixRecording);
    if (!state.tapeReady) {
        state.tapeReady = true;
        const std::vector<Recording> all = listRecordings(recordFolder(state.prefs.mixRecording), ".wav");
        if (!all.empty()) tape->choose(all.front().path);
    }
    for (int v = 0; v < kMaxTracks; ++v) {
        const std::size_t k = static_cast<std::size_t>(v);
        const TrackRecording& r = state.prefs.trackRecording[k];
        // A mic track always records takes. Save Project and Export Track turn them into files.
        const bool mic = engine.tracks().track(v).mic().on();
        engine.tracks().track(v).looper().setFilling(r.loop || mic);
        const std::pair<RecordFormat, std::string> now{mic ? RecordFormat{} : r.file, "track " + std::to_string(v + 1) + " " + presets.shownName(engine, v)};
        if (now == state.sentFormats[k]) continue;
        tape->setTrackFormat(v, now.first, now.second);
        state.sentFormats[k] = now;
    }
    while (const auto message = tape->takeMessage()) say(state, *message, 10.0);
}

void drawRecordInto(const Style& s, PanelState& state, AudioEngine& engine, int track, float width) {
    TrackRecording& r = state.prefs.trackRecording[static_cast<std::size_t>(track)];
    std::string into;
    for (const auto& [on, name] : {std::pair{r.loop, "loop"}, std::pair{r.file.midi, "MIDI"}, std::pair{r.file.wav, "WAV"}})
        if (on) into += (into.empty() ? "" : ", ") + std::string(name);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (button(s, "##into", false, ImVec2(width, em::kRow * s.px))) ImGui::OpenPopup("into");
    hint("What Rec records into: this track's loop, a MIDI file, a WAV file, or several of them. Quality and folder are here too.");
    textAt(s.small, ImVec2(p.x + 0.4f * s.px, p.y + (em::kRow * s.px - s.small->FontSize) * 0.5f), width - 0.8f * s.px, 0.5f,
           packColor(s.theme.text), "to " + into);
    if (!ImGui::BeginPopup("into")) return;
    const auto option = [&](const char* id, const char* what, bool& on) {
        if (toggle(s, id, on)) on = !on;
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(what);
    };
    ImGui::PushFont(s.bold);
    ImGui::Text("Rec on track %d records into", track + 1);
    ImGui::PopFont();
    option("loop", "its loop", r.loop);
    if (engine.recorder()) {
        option("midi", "a MIDI file: the notes, to use again with any sound", r.file.midi);
        option("wav", "a WAV file: this track's finished sound, before the mixer", r.file.wav);
        if (r.file.wav || r.file.midi) {
            ImGui::Separator();
            formatFields(s, state, r.file, r.file.wav);
            if (button(s, "Use this for all tracks")) state.prefs.trackRecording.fill(TrackRecording{r});
        }
        ImGui::Separator();
        if (ImGui::BeginMenu("Load a MIDI file into this track's loop")) {
            const std::vector<Recording> files = listRecordings(recordFolder(r.file), ".mid");
            if (files.empty()) ImGui::TextDisabled("There are none in %s yet.", recordFolder(r.file).string().c_str());
            for (const Recording& f : files)
                if (ImGui::MenuItem(f.name.c_str())) loadNotes(state, engine, track, f);
            ImGui::EndMenu();
        }
    }
    r.loop = r.loop || (!r.file.midi && !r.file.wav);
    ImGui::EndPopup();
}

void drawTape(const Style& s, PanelState& state, AudioEngine& engine, float width, bool tall) {
    Recorder& tape = *engine.recorder();
    ImGui::PushID("tape");
    if (!tall) {
        ImGui::BeginGroup();
        buttons(s, engine, tape);
        ImGui::EndGroup();
        const float space = ImGui::GetStyle().ItemSpacing.x, moreW = buttonWidth("Edit") + space + buttonWidth("Files and quality…");
        const float left = width - ImGui::GetItemRectSize().x - moreW - 2 * space;
        if (left > 6.f * s.px) {
            ImGui::SameLine();
            picture(s, state, tape, ImVec2(left, em::kRow * s.px));
        }
        flow(moreW);
        editButton(s, state, tape);
        ImGui::SameLine();
        moreButton(s, state, tape);
        ImGui::PopID();
        return;
    }
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float pad = 0.4f * s.px, inside = width - 2 * pad, gap = 0.35f * s.px, row = em::kRow * s.px;
    ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + width, p.y + kTapeH * s.px), packColor(s.theme.control, 0.55f), 0.3f * s.px);
    ImGui::SetCursorScreenPos(ImVec2(p.x + pad, p.y + gap));
    ImGui::BeginGroup();
    buttons(s, engine, tape);
    ImGui::EndGroup();
    explain(s, "mix.tape", p, ImVec2(p.x + width, p.y + kTapeH * s.px));
    const float used = ImGui::GetItemRectSize().x, titleW = inside - used - s.px;
    if (titleW > 4.f * s.px)
        textAt(s.bold, ImVec2(p.x + pad + used + s.px, p.y + gap + (row - s.bold->FontSize) * 0.5f), titleW, 1.f, packColor(s.theme.text), "Full mix");
    const float pictureH = kTapeH * s.px - 2 * row - 4 * gap;
    ImGui::SetCursorScreenPos(ImVec2(p.x + pad, p.y + row + 2 * gap));
    picture(s, state, tape, ImVec2(inside, pictureH));
    ImGui::SetCursorScreenPos(ImVec2(p.x + pad, p.y + row + pictureH + 3 * gap));
    refreshList(state, tape);
    const fs::path chosen = tape.chosen();
    const float moreW = buttonWidth("Edit") + gap + buttonWidth("Files and quality…");
    ImGui::BeginDisabled(tape.recordingMix());
    ImGui::SetNextItemWidth(std::max(6.f * s.px, inside - moreW - gap));
    if (ImGui::BeginCombo("##recording", chosen.stem().string().c_str(), ImGuiComboFlags_HeightLarge)) {
        if (ImGui::IsWindowAppearing()) state.recordingsCount = -1;  // files may have come and gone
        for (const Recording& r : state.recordings)
            if (ImGui::Selectable(r.name.c_str(), r.path == chosen)) tape.choose(r.path);
        if (state.recordings.empty()) ImGui::TextDisabled("Nothing recorded yet.");
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0, gap);
    editButton(s, state, tape);
    ImGui::SameLine(0, gap);
    moreButton(s, state, tape);
    ImGui::PopID();
}

}  // namespace synth::ui
