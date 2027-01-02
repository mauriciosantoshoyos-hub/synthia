// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/tracks.h"

#include "core/param_text.h"
#include "gui/fader_lanes.h"
#include "gui/mic_panel.h"
#include "gui/preset_menus.h"
#include "gui/sound_editor.h"
#include "gui/project_panel.h"
#include "gui/song_panel.h"
#include "gui/tape_panel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace synth::ui {
namespace {

std::string idOf(int track, const char* what) { return "voice" + std::to_string(track + 1) + "." + what; }

float meterOf(float peak) { return clampf((linToDb(peak) + 60.f) / 66.f, 0.f, 1.f); }

/// Mute and solo, in the colors that mixing desks use.
void muteAndSolo(const Style& s, FinalMixer& mix, int track, ImVec2 size, bool upright) {
    if (litButton(s, "M", mix.muted(track), s.theme.record, s.theme.onRecord, size)) mix.setMuted(track, !mix.muted(track));
    hint(mix.muted(track) ? "Muted. Click to hear this track again." : "Mute this track.");
    mappable(s, idOf(track, "mixer.mute"));
    if (!upright) ImGui::SameLine(0, 0.2f * s.px);
    if (litButton(s, "S", mix.soloed(track), s.theme.modulation, s.theme.onModulation, size)) mix.setSoloed(track, !mix.soloed(track));
    hint("Solo: hear only the tracks with this on.");
    mappable(s, idOf(track, "mixer.solo"));
}

/// The same for everything together.
void muteAll(const Style& s, AudioEngine& engine, ImVec2 size) {
    if (litButton(s, "M", engine.muted(), s.theme.record, s.theme.onRecord, size)) engine.setMuted(!engine.muted());
    hint(engine.muted() ? "Everything is muted. Click to hear it again." : "Mute everything. A recording still gets the full mix.");
    mappable(s, "master.mute");
}

ImVec4 fromRgb(Rgb c) { return ImGui::ColorConvertU32ToFloat4(IM_COL32((c >> 16) & 255u, (c >> 8) & 255u, c & 255u, 255)); }

/// The track's color. A click opens a choice of others.
void colorButton(const Style& s, AudioEngine& engine, int track, ImVec2 size) {
    TrackManager& tracks = engine.tracks();
    std::optional<Rgb>& own = tracks.track(track).label().color;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + size.x, p.y + size.y);
    if (ImGui::InvisibleButton("color", size)) ImGui::OpenPopup("track color");
    const bool hot = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, q, packColor(trackColor(s, engine, track)), 0.3f * s.px);
    if (hot) dl->AddRect(p, q, packColor(s.theme.text), 0.3f * s.px, 0, std::max(1.5f, 0.1f * s.px));
    hint("The color of this track, in the mixer, the song and the visualizer. Click to choose another one.");
    explain(s, "track.color");
    ImGui::SetNextWindowPos(ImVec2(p.x, q.y + 0.3f * s.px), ImGuiCond_Appearing);
    if (!ImGui::BeginPopup("track color")) return;
    const float swatch = 1.7f * s.px, space = 0.3f * s.px;
    ImGui::TextDisabled("Color of track %d", track + 1);
    for (std::size_t i = 0; i < kTrackColors.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        if (i % 8) ImGui::SameLine(0, space);
        const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + swatch, a.y + swatch);
        if (ImGui::InvisibleButton("swatch", ImVec2(swatch, swatch))) own = kTrackColors[i];
        ImDrawList* menu = ImGui::GetWindowDrawList();
        menu->AddRectFilled(a, b, packColor(fromRgb(kTrackColors[i])), 0.3f * s.px);
        if (own == kTrackColors[i] || ImGui::IsItemHovered()) menu->AddRect(a, b, packColor(s.theme.text), 0.3f * s.px, 0, std::max(1.5f, 0.12f * s.px));
        ImGui::PopID();
    }
    const float width = 8 * swatch + 7 * space;
    const ImVec4 now = fromRgb(own.value_or(kTrackColors[static_cast<std::size_t>(track)]));
    std::array<float, 3> rgb{now.x, now.y, now.z};
    ImGui::SetNextItemWidth(width);
    if (ImGui::ColorPicker3("##any", rgb.data(), ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoSmallPreview | ImGuiColorEditFlags_NoOptions | ImGuiColorEditFlags_DisplayHex)) {
        const auto part = [&](std::size_t i) { return static_cast<Rgb>(std::lround(255.f * clampf(rgb[i], 0.f, 1.f))); };
        own = part(0) << 16 | part(1) << 8 | part(2);
    }
    if (button(s, "One that no other track has")) {
        std::vector<Rgb> others;
        for (int v = 0; v < tracks.trackCount(); ++v)
            if (const auto c = tracks.track(v).label().color; c && v != track) others.push_back(*c);
        own = spareColor(others);
    }
    ImGui::EndPopup();
}

/// The color of the track, what the user calls it, and a note about it. In narrow windows the texts get smaller, so that
/// they stay beside each other.
void labelRow(const Style& s, AudioEngine& engine, int track, float width) {
    TrackLabel& label = engine.tracks().track(track).label();
    const float square = em::kRow * s.px, gap = 0.4f * s.px;
    colorButton(s, engine, track, ImVec2(square, square));
    ImGui::SameLine(0, gap);
    width -= square + gap;
    const float nameW = std::min(15.f * s.px, 0.38f * width);
    ImGui::PushFont(s.bold);
    textField("##title", "Name this track", label.name, nameW, TrackLabel::kNameMost);
    ImGui::PopFont();
    if (!ImGui::IsItemActive()) hint("What you call this track. Without a name, it goes by its preset.");
    explain(s, "track.name");
    ImGui::SameLine(0, gap);
    textField("##remark", "Add a note", label.remark, width - nameW - gap, TrackLabel::kRemarkMost);
    // A long note doesn't fit into its field.
    const bool cut = ImGui::CalcTextSize(label.remark.c_str()).x > width - nameW - gap - 2 * ImGui::GetStyle().FramePadding.x;
    if (!ImGui::IsItemActive()) hint(cut ? label.remark : "A note to yourself about this track.");
    explain(s, "track.note");
}

/// The number of a track, which selects it. A strip at its foot shows how loud it is.
void selectButton(const Style& s, AudioEngine& engine, int track, ImVec2 size) {
    TrackManager& tracks = engine.tracks();
    const bool selected = tracks.selectedIndex() == track;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.f, ImGui::GetStyle().FramePadding.y));  // two digits fit only without
    if (button(s, std::to_string(track + 1).c_str(), selected, size)) tracks.setSelected(track);
    ImGui::PopStyleVar();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float level = meterOf(tracks.track(track).peak()), h = 0.2f * s.px;
    if (level > 0.f)
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(a.x, b.y - h), ImVec2(a.x + (b.x - a.x) * level, b.y),
                                                  packColor(s.theme.modulation), h * 0.5f);
    const std::string number = std::to_string(track + 1);
    hint((selected ? "The panel below shows track " : "Show and play track ") + number + ".\n" +
         (tracks.routing() == Routing::Selected    ? "Your keyboard plays the selected track."
          : tracks.routing() == Routing::ByChannel ? "It plays MIDI channel " + number + "."
          : tracks.routing() == Routing::Layered   ? "It plays every note, along with the other tracks."
                                                   : "Notes are shared out among all tracks."));
    mappable(s, idOf(track, "select"));
}

/// How many notes the track plays at once.
void notesMenu(const Style& s, NoteSettings& notes, float width) {
    const int now = notes.choice(NoteSettings::PNotes);
    const auto text = [](int n) { return std::to_string(n) + (n == 1 ? " note" : " notes"); };
    ImGui::SetNextItemWidth(width);
    const bool open = ImGui::BeginCombo("##notes", text(now).c_str(), ImGuiComboFlags_HeightLarge);
    if (open) {
        ImGui::TextDisabled("Notes at once");
        for (int n = 1; n <= kMaxNotes; ++n)
            if (ImGui::Selectable(text(n).c_str(), n == now)) notes.setParam(NoteSettings::PNotes, static_cast<float>(n));
        ImGui::EndCombo();
    }
    if (!open)
        hint("How many notes this track plays at once.\n\n1: one note, as for a bass or a lead. Overlapping notes can glide.\n"
             "2 to 8: chords. Every note gets an oscillator, filters, an envelope and an amp of its own, and the sequencer gets a row for each.");
    mappable(s, notes, NoteSettings::PNotes);
}

/// Length and snapping, behind one button.
/// @param snaps Whether there are notes that can be moved onto the beat.
void loopLength(const Style& s, Looper& loop, float width, bool snaps) {
    const ParamInfo& bars = loop.paramInfo(Looper::PBars);
    const ParamInfo& snap = loop.paramInfo(Looper::PQuantize);
    ImGui::SetNextItemWidth(width);
    const bool open = ImGui::BeginCombo("##length", bars.choices[loop.choice(Looper::PBars)], ImGuiComboFlags_HeightLarge);
    if (open) {
        ImGui::TextDisabled("Length");
        for (int i = 0; i < bars.choiceCount; ++i)
            if (ImGui::Selectable(bars.choices[i], loop.choice(Looper::PBars) == i))
                loop.setParam(Looper::PBars, static_cast<float>(i));
        if (snaps) {
            ImGui::Separator();
            ImGui::TextDisabled("Move notes to the nearest");
        }
        ImGui::PushID("snap");
        for (int i = 0; snaps && i < snap.choiceCount; ++i)
            if (ImGui::Selectable(i == 0 ? "Off: keep my timing" : snap.choices[i], loop.choice(Looper::PQuantize) == i))
                loop.setParam(Looper::PQuantize, static_cast<float>(i));
        ImGui::PopID();
        ImGui::EndCombo();
    }
    if (!open) hint(snaps ? "How long the loop is, and whether recorded notes are moved onto the beat." : "How long a take is. Rec stops by itself after that. Choose it before you record.");
    mappable(s, loop, Looper::PBars);
}

/// The notes of the loop, high ones at the top, with a line where it plays.
void loopPicture(const Style& s, const Looper& loop, ImVec4 color, ImVec2 size) {
    const Theme& t = s.theme;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q(p.x + size.x, p.y + size.y);
    dl->AddRectFilled(p, q, packColor(t.graph), 0.25f * s.px);
    const int beats = static_cast<int>(loop.beats());
    const float ticks = static_cast<float>(beats * kLoopTicks), line = std::max(1.f, 0.05f * s.px);
    for (int b = 1; b < beats; ++b) {
        if (beats > 16 && b % 4) continue;  // only bar lines fit
        const float x = p.x + size.x * static_cast<float>(b) / static_cast<float>(beats);
        dl->AddLine(ImVec2(x, p.y), ImVec2(x, q.y), packColor(t.graphGrid, b % 4 ? 0.6f : 1.f), b % 4 ? line : 2 * line);
    }
    const std::vector<LoopNote> notes = loop.notes();
    int low = 127, high = 0;
    for (const LoopNote& n : notes) {
        low = std::min<int>(low, n.note);
        high = std::max<int>(high, n.note);
    }
    // At least an octave, so that two neighboring notes don't look far apart.
    const int spare = std::max(0, 12 - (high - low));
    const float bottom = static_cast<float>(low - spare / 2), range = static_cast<float>(high - low + spare);
    const float pad = 0.2f * s.px, bar = std::max(2.f, 0.2f * s.px);
    const ImU32 ink = packColor(loop.on() ? color : t.muted);
    for (const LoopNote& n : notes) {
        const float y = q.y - pad - bar - (size.y - 2 * pad - bar) * (static_cast<float>(n.note) - bottom) / range;
        const float from = size.x * static_cast<float>(n.start) / ticks;
        const float to = from + std::max(2.f, size.x * static_cast<float>(n.length) / ticks - 1.f);
        dl->AddRectFilled(ImVec2(p.x + from, y), ImVec2(p.x + std::min(to, size.x), y + bar), ink);
        if (to > size.x) dl->AddRectFilled(ImVec2(p.x, y), ImVec2(p.x + std::min(to - size.x, size.x), y + bar), ink);
    }
    if (notes.empty())
        textAt(s.small, ImVec2(p.x + 0.5f * s.px, p.y + (size.y - s.small->FontSize) * 0.5f), size.x - s.px, 0.f,
               packColor(t.muted), loop.recording() ? "Play something…" : "No loop yet");
    if (loop.position() >= 0.f) {
        const float x = p.x + size.x * loop.position();
        dl->AddLine(ImVec2(x, p.y), ImVec2(x, q.y), packColor(loop.recording() ? t.record : t.accent), std::max(1.5f, 0.12f * s.px));
    }
    if (loop.recording()) dl->AddRect(p, q, packColor(t.record), 0.25f * s.px, 0, std::max(1.5f, 0.1f * s.px));
}

/// What Rec does.
void recordTrack(PanelState& state, AudioEngine& engine, int track) {
    Track& all = engine.tracks().track(track);
    const bool on = !all.looper().recording();
    if (on && all.mic().on() && !state.mic.running) say(state, "There is no microphone: " + state.mic.status + ". Choose one in Settings.", 10.0);
    else engine.record(track, on);
}

void drawTrack(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets, int track, bool& remove) {
    TrackManager& tracks = engine.tracks();
    Track& all = tracks.track(track);
    Looper& loop = all.looper();
    const bool mic = all.mic().on();
    const float row = em::kRow * s.px, gap = 0.2f * s.px, space = ImGui::GetStyle().ItemSpacing.x;
    const ImVec2 square(row, row);
    const float menuW = 11.f * s.px, lengthW = 5.6f * s.px, slotW = 3.1f * s.px;
    const float presetW = 2 * row + menuW + buttonWidth("Save Preset") + signWidth() + 4 * gap;
    const float notesW = 5.6f * s.px, line = ImGui::GetContentRegionAvail().x;
    const float recW = buttonWidth("● Rec"), loopW = buttonWidth("Loop"), clearW = signWidth();
    // In the narrowest windows, this button gives way, or the last one would be cut off.
    const float editW = buttonWidth("Edit");
    const float others = recW + loopW + slotW + lengthW + clearW + row + 6 * gap + (mic ? editW + gap : 0.f);
    const float intoW = std::clamp(line - others, 4.6f * s.px, 8.6f * s.px);
    const float loopRow = others + intoW, muteW = 2 * row + gap;
    // The picture takes what is left of the line. In a narrow window everything about the loop gets its own line.
    const float least = 7.f * s.px;
    const float exportW = buttonWidth("Export Track");
    const float spare = line - row - presetW - notesW - muteW - exportW - loopRow - 5 * space;
    // In a very narrow one, so does the picture.
    const bool pictureBelow = spare < least && line - loopRow < 3.f * s.px;
    const float pictureW = spare >= least ? spare : pictureBelow ? line : line - loopRow;

    labelRow(s, engine, track, line);
    selectButton(s, engine, track, square);
    flow(presetW);
    ImGui::BeginGroup();
    drawTrackPreset(s, state, engine, presets, track, menuW);
    ImGui::EndGroup();

    flow(notesW);
    if (mic) micMeter(s, state, engine, ImVec2(notesW, row));
    else notesMenu(s, all.notes(), notesW);

    flow(muteW);
    ImGui::BeginGroup();
    muteAndSolo(s, tracks.mixer(), track, square, false);
    ImGui::EndGroup();

    flow(exportW);
    if (button(s, "Export Track")) exportTrack(state, engine, presets, track);
    hint("Save this track into a folder: a file that brings it back with Import Track, and a MIDI and a WAV file.\n"
         "Quality and place are chosen under Save Project.");
    explain(s, "track.export");

    flow(pictureBelow ? loopRow : loopRow + pictureW);
    ImGui::BeginGroup();
    if (litButton(s, "● Rec", loop.recording(), s.theme.record, s.theme.onRecord)) {
        recordTrack(state, engine, track);
    }
    hint(mic ? loop.recording() ? "Recording one round. Click to stop earlier; the rest of the take stays as it was."
                                : "Record your voice for one round of this loop. When nothing plays yet, four clicks count you in.\nUse headphones, or the music gets into the recording."
         : !loop.recording() ? "Record this track into what is chosen on the right."
         : loop.filling()  ? "Recording. Every round adds to the loop. Click to stop recording; the loop goes on."
                           : "Recording to a file. Click to stop.");
    mappable(s, idOf(track, "loop.record"));
    ImGui::SameLine(0, gap);
    if (mic) {
        hearButton(s, all.mic(), idOf(track, "mic.hear"), ImVec2(intoW, row));
    } else {
        drawRecordInto(s, state, engine, track, intoW);
        explain(s, "record.into");
    }
    ImGui::SameLine(0, gap);
    const bool looping = all.loopRuns() && !engine.song().on();
    if (button(s, "Loop", looping)) engine.loop(track, !looping);
    hint(looping ? "The loop plays along with the transport. Click to stop it." : engine.song().on() ? "Play this track's loop. That switches the song off." : "Play this track's loop.");
    mappable(s, idOf(track, "loop.on"));
    ImGui::SameLine(0, gap);
    loopMenu(s, all, slotW);
    ImGui::SameLine(0, gap);
    loopLength(s, loop, lengthW, !mic);
    const auto picture = [&] {
        if (mic) {
            const bool can = all.loopFilled(loop.slot()) && !loop.recording();
            takePicture(s, engine, all, trackColor(s, engine, track), ImVec2(pictureBelow ? pictureW - editW - gap : pictureW, row));
            if (can && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) editTake(state, track, loop.slot());
            hint("What you sang, over " + std::string(kLoopBarNames[loop.choice(Looper::PBars)]) + ". Double-click to edit it.\n\nA take keeps its speed: at another tempo it no longer fits, so set the tempo first.");
            explain(s, "mic.take");
            ImGui::SameLine(0, gap);
            ImGui::BeginDisabled(!can);
            if (button(s, "Edit")) editTake(state, track, loop.slot());
            ImGui::EndDisabled();
            hint("Cut, silence, fade, make louder and more.");
            explain(s, "edit");
            return;
        }
        loopPicture(s, loop, trackColor(s, engine, track), ImVec2(pictureW, row));
        hint(loop.size() == 0 ? "Press Rec and play. What you played repeats from the next round on."
                              : std::to_string(loop.size()) + (loop.size() == 1 ? " note" : " notes") + " in the loop.");
        explain(s, "loop.picture");
    };
    if (!pictureBelow) {
        ImGui::SameLine(0, gap);
        picture();
    }
    ImGui::SameLine(0, gap);
    const bool undo = mic && !all.loopFilled(loop.slot()) && all.mic().takes().hasBefore(loop.slot());
    ImGui::BeginDisabled(!undo && !all.loopFilled(loop.slot()));
    if (signButton(s, undo ? "Undo###clear" : "Clear###clear")) {
        if (undo) all.mic().takes().bringBack(loop.slot());
        else all.clearLoop(loop.slot());
    }
    ImGui::EndDisabled();
    hint(undo ? "Bring the take back." : mic ? "Clear: take this take away. Until you record another one, the button brings it back." : "Clear: erase the loop.");
    mappable(s, idOf(track, "loop.clear"));
    ImGui::SameLine(0, gap);
    ImGui::BeginDisabled(tracks.trackCount() <= 1);
    if (button(s, "×", false, square)) remove = true;
    ImGui::EndDisabled();
    hint("Take this track away. The others stay as they are, and “Add a track” brings it back with its sound.");
    if (tracks.selectedIndex() == track || s.help) mappable(s, "voices.remove");
    ImGui::EndGroup();
    if (pictureBelow) picture();
}

/// What one needs to know about a track that isn't selected, in one row. A click on its number or name opens it.
void foldedTrack(const Style& s, PanelState& state, AudioEngine& engine, const PresetStore& presets, int track) {
    TrackManager& tracks = engine.tracks();
    Track& all = tracks.track(track);
    Looper& loop = all.looper();
    const float row = em::kRow * s.px, gap = 0.2f * s.px, space = ImGui::GetStyle().ItemSpacing.x, line = ImGui::GetContentRegionAvail().x;
    const ImVec2 square(row, row);
    const float nameW = std::min(15.f * s.px, 0.34f * line), pictureW = line - 4 * row - buttonWidth("● Rec") - buttonWidth("Loop") - nameW - 2 * gap - 5 * space;
    colorButton(s, engine, track, square);
    ImGui::SameLine();
    selectButton(s, engine, track, square);
    ImGui::SameLine();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("open", ImVec2(nameW, row))) tracks.setSelected(track);
    textAt(s.bold, ImVec2(p.x, p.y + (row - s.bold->FontSize) * 0.5f), nameW, 0.f, packColor(ImGui::IsItemHovered() ? s.theme.accent : s.theme.text), presets.shownName(engine, track));
    hint("Select this track and show everything about it." + (all.label().remark.empty() ? "" : "\n\n" + all.label().remark));
    explain(s, "select");
    ImGui::SameLine();
    muteAndSolo(s, tracks.mixer(), track, square, false);
    ImGui::SameLine();
    if (litButton(s, "● Rec", loop.recording(), s.theme.record, s.theme.onRecord)) recordTrack(state, engine, track);
    hint("Record this track. That also selects it.");
    mappable(s, idOf(track, "loop.record"));
    ImGui::SameLine();
    const bool looping = all.loopRuns() && !engine.song().on();
    if (button(s, "Loop", looping)) engine.loop(track, !looping);
    hint(looping ? "Stop this track's loop." : "Play this track's loop.");
    mappable(s, idOf(track, "loop.on"));
    if (pictureW < 3.f * s.px) return;
    ImGui::SameLine();
    if (all.mic().on()) takePicture(s, engine, all, trackColor(s, engine, track), ImVec2(pictureW, row));
    else loopPicture(s, loop, trackColor(s, engine, track), ImVec2(pictureW, row));
    explain(s, all.mic().on() ? "mic.take" : "loop.picture");
}

}  // namespace

ImVec4 trackColor(const Style& s, AudioEngine& engine, int track) {
    const Rgb own = engine.tracks().track(track).label().color.value_or(kTrackColors[static_cast<std::size_t>(track) % kTrackColors.size()]);
    return standOut(fromRgb(own), s.theme.graph, 1.8f);
}

void addTrack(PanelState& state, AudioEngine& engine, PresetStore& presets, bool mic) {
    presets.addTrack(engine, mic);
    state.editedCheck = 0.0;
}

void removeTrack(PanelState& state, AudioEngine& engine, PresetStore& presets, int track) {
    if (engine.tracks().trackCount() <= 1) return;
    // Each track keeps its own way of recording. Recordings of tracks that move up end here.
    auto& formats = state.prefs.trackRecording;
    for (int v = track; v < kMaxTracks; ++v) engine.tracks().track(v).looper().setParam(Looper::PRecord, 0.f);
    std::rotate(formats.begin() + track, formats.begin() + track + 1, formats.begin() + engine.tracks().trackCount());
    presets.removeTrack(engine, track);
    state.editedCheck = 0.0;
}

void drawTracks(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets) {
    TrackManager& tracks = engine.tracks();
    int toRemove = -1;
    for (int v = 0; v < tracks.trackCount(); ++v) {
        const bool selected = tracks.selectedIndex() == v;
        ImGui::PushID(v);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, s.theme.bar);
        ImGui::PushStyleColor(ImGuiCol_Border, selected ? s.theme.accent : s.theme.border);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, s.size(0.4f, 0.35f));
        ImGui::BeginChild("track", ImVec2(0, 0),
                          ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
        explainWindow(s, "track");
        bool remove = false;
        if (state.prefs.foldTracks && !selected) foldedTrack(s, state, engine, presets, v);
        else drawTrack(s, state, engine, presets, v, remove);
        if (remove) toRemove = v;
        ImGui::EndChild();
        ImGui::PopID();
    }
    if (tracks.trackCount() < kMaxTracks) {
        if (button(s, "+ Add a track")) addTrack(state, engine, presets, false);
        hint("Up to " + std::to_string(kMaxTracks) + ". The others stay as they are.");
        mappable(s, "voices.add");
        flow(buttonWidth("+ Add a mic track"));
        if (button(s, "+ Add a mic track")) addTrack(state, engine, presets, true);
        hint("A track for your voice, or anything else that a microphone hears.");
        mappable(s, "voices.add.mic");
        flow(buttonWidth("Import Track…"));
    }
    drawTrackImport(s, state, engine, presets);
    if (tracks.trackCount() > 1) {
        flow(buttonWidth("Fold the others"));
        if (button(s, "Fold the others", state.prefs.foldTracks)) state.prefs.foldTracks = !state.prefs.foldTracks;
        hint(state.prefs.foldTracks ? "Show everything about every track again." : "Show only the selected track in full. The others get one slim row each, so that many tracks fit on the screen.");
        explain(s, "tracks.fold");
    }
    if (toRemove >= 0) removeTrack(state, engine, presets, toRemove);
}

// --- Mixer -------------------------------------------------------------------------------------

namespace {

const ParamInfo& levelInfo() {
    static const ParamInfo level{"level", "Level", kSilentDb, kMaxMixDb, 0, "dB", ParamCurve::Linear, false};
    return level;
}
const ParamInfo& panInfo() {
    static const ParamInfo pan{"pan", "Pan", -1, 1, 0, "%", ParamCurve::Linear, false};
    return pan;
}

Value levelOf(FinalMixer& mix, int track) {
    return {levelInfo(), mix.trackLevelDb(track), [&mix, track](float v) { mix.setTrackLevelDb(track, v); }, idOf(track, "mixer.level")};
}
Value panOf(FinalMixer& mix, int track) {
    return {panInfo(), mix.trackPan(track), [&mix, track](float v) { mix.setTrackPan(track, v); }, idOf(track, "mixer.pan")};
}
Value masterOf(FinalMixer& mix) {
    return {levelInfo(), mix.masterDb(), [&mix](float v) { mix.setMasterDb(v); }, "master.level"};
}

void limitLight(const Style& s, bool limiting) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(s.size(4.2f, 1.6f));
    textAt(s.small, ImVec2(p.x, p.y + 0.3f * s.px), 4.2f * s.px, 0.f, packColor(limiting ? s.theme.accent : s.theme.muted),
           limiting ? "● Limit" : "○ Limit");
    hint("Lights up while the limiter turns the mix down to prevent clipping.");
    explain(s, "limit");
}

constexpr float kStripMin = 5.4f, kStripMax = 8.f, kFaderH = 5.2f, kNameH = 1.5f;  // in ems

/// The name on top, the fader below it, and room on its right for the rest.
/// @return Where the rest starts.
ImVec2 stripFrame(const Style& s, ImVec2 p, float width, bool selected, const std::string& number, const std::string& name,
                  const Value& level, float meter) {
    const ImVec2 q(p.x + width, p.y + (kNameH + kFaderH + 1.75f) * s.px);
    const float pad = 0.35f * s.px;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, q, packColor(s.theme.control, 0.55f), 0.3f * s.px);
    if (selected) dl->AddRect(p, q, packColor(s.theme.accent), 0.3f * s.px, 0, std::max(1.f, 0.08f * s.px));
    const float y = p.y + (kNameH * s.px - s.small->FontSize) * 0.5f;
    const float numberW = number.empty() ? 0.f : (number.size() > 1 ? 1.5f : 1.f) * s.px;
    textAt(s.bold, ImVec2(p.x + pad, p.y + (kNameH * s.px - s.bold->FontSize) * 0.5f), 2.f * s.px, 0.f,
           packColor(selected ? s.theme.accent : s.theme.text), number);
    textAt(s.small, ImVec2(p.x + pad + numberW, y), width - 2 * pad - numberW, 0.f, packColor(s.theme.text), name);
    ImGui::SetCursorScreenPos(ImVec2(p.x + pad, p.y + kNameH * s.px));
    const std::string db = decibelText(level.value);
    fader(s, level, s.size(2.2f, kFaderH), db, meter);
    textAt(s.small, ImVec2(p.x + pad, q.y - 1.35f * s.px), width - 2 * pad, 0.f, packColor(s.theme.muted), db);
    return ImVec2(p.x + pad + 2.7f * s.px, p.y + kNameH * s.px);
}

constexpr float kStripsH = kNameH + kFaderH + 1.75f, kMasterW = 7.4f;

/// The button for keyframes, in the lower right corner of a strip.
void stripKey(const Style& s, AudioEngine& engine, int fader, ImVec2 strip, float width) {
    const ImVec2 size = s.size(1.5f, 1.4f);
    ImGui::SetCursorScreenPos(ImVec2(strip.x + width - size.x - 0.15f * s.px, strip.y + kStripsH * s.px - size.y - 0.1f * s.px));
    keyButton(s, engine, fader, size);
}

void drawStrips(const Style& s, AudioEngine& engine, const PresetStore& presets, float width) {
    TrackManager& tracks = engine.tracks();
    FinalMixer& mix = tracks.mixer();
    const float gap = 0.35f * s.px;
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const int count = tracks.trackCount();
    for (int v = 0; v < count; ++v) {
        const ImVec2 p(o.x + static_cast<float>(v) * (width + gap), o.y);
        ImGui::PushID(v);
        ImGui::SetCursorScreenPos(p);
        if (ImGui::InvisibleButton("name", ImVec2(width, kNameH * s.px))) tracks.setSelected(v);
        hint("Track " + std::to_string(v + 1) + ": “" + presets.shownName(engine, v) + "”. Click to select it." + (tracks.track(v).label().remark.empty() ? "" : "\n\n" + tracks.track(v).label().remark));
        explain(s, "select");
        const ImVec2 side = stripFrame(s, p, width, tracks.selectedIndex() == v, std::to_string(v + 1), presets.shownName(engine, v),
                                       levelOf(mix, v), meterOf(tracks.track(v).peak()));
        ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + width, p.y + 0.25f * s.px), packColor(trackColor(s, engine, v)), 0.12f * s.px);
        explain(s, "mixer", p, ImVec2(p.x + width, p.y + kStripsH * s.px));
        ImGui::SetCursorScreenPos(ImVec2(side.x + 0.1f * s.px, side.y));
        miniKnob(s, panOf(mix, v));
        ImGui::SetCursorScreenPos(ImVec2(side.x, side.y + 1.9f * s.px));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, s.size(0.15f, 0.15f));
        ImGui::BeginGroup();
        muteAndSolo(s, mix, v, s.size(1.8f, 1.55f), true);
        ImGui::EndGroup();
        ImGui::PopStyleVar();
        stripKey(s, engine, v, p, width);
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(static_cast<float>(count) * (width + gap), kStripsH * s.px));
}

void drawMasterStrip(const Style& s, PanelState& state, AudioEngine& engine, ImVec2 p) {
    FinalMixer& mix = engine.tracks().mixer();
    ImGui::PushID("master");
    const ImVec2 side = stripFrame(s, p, kMasterW * s.px, false, "", "Master", masterOf(mix), meterOf(state.outputLevel));
    explain(s, "master", p, ImVec2(p.x + kMasterW * s.px, p.y + kStripsH * s.px));
    ImGui::SetCursorScreenPos(ImVec2(side.x, side.y + 0.1f * s.px));
    limitLight(s, mix.limiting());
    ImGui::SetCursorScreenPos(ImVec2(side.x, side.y + 1.9f * s.px));
    muteAll(s, engine, s.size(1.8f, 1.55f));
    stripKey(s, engine, kMasterFader, p, kMasterW * s.px);
    ImGui::PopID();
}

/// More strips than fit: they can be moved sideways, and the selected one comes into view. The master stays.
void drawManyStrips(const Style& s, PanelState& state, AudioEngine& engine, const PresetStore& presets) {
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float room = ImGui::GetContentRegionAvail().x - (kMasterW + 0.4f) * s.px, width = (kStripMin + 0.3f) * s.px, step = width + 0.35f * s.px;
    const float height = kStripsH * s.px + ImGui::GetStyle().ScrollbarSize;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::SetNextWindowContentSize(ImVec2(step * static_cast<float>(engine.tracks().trackCount()), 0));
    // There is nothing to scroll up or down, so the wheel moves the strips.
    ImGui::BeginChild("strips", ImVec2(room, height), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::PopStyleVar();
    if (const float wheel = ImGui::GetIO().MouseWheel; wheel != 0.f && ImGui::IsWindowHovered()) ImGui::SetScrollX(ImGui::GetScrollX() - 2.f * step * wheel);
    const int selected = engine.tracks().selectedIndex();
    if (std::exchange(state.stripShown, selected) != selected) {
        const float from = step * static_cast<float>(selected), seen = from - ImGui::GetScrollX();
        if (seen < 0.f || seen + width > room) ImGui::SetScrollX(std::max(0.f, from - 0.5f * (room - width)));
    }
    drawStrips(s, engine, presets, width);
    ImGui::EndChild();
    drawMasterStrip(s, state, engine, ImVec2(o.x + room + 0.4f * s.px, o.y));
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(1, height));
}

void drawSliders(const Style& s, PanelState& state, AudioEngine& engine) {
    FinalMixer& mix = engine.tracks().mixer();
    const int count = engine.tracks().trackCount();
    const float gap = ImGui::GetStyle().ItemSpacing.x, knobW = 1.9f * s.px, masterW = 16.5f * s.px;
    const float room = ImGui::GetContentRegionAvail().x - masterW - gap;
    const int columns = std::clamp(static_cast<int>(room / (9.f * s.px)), 1, count);
    const float stripW = std::min(13.f * s.px, room / static_cast<float>(columns) - gap);
    // Many tracks in a narrow window would leave no room for the rest of the panel.
    const float rowH = 1.6f * s.px + ImGui::GetStyle().ItemSpacing.y;
    const bool scrolls = (count + columns - 1) / columns > 3;
    if (scrolls) ImGui::BeginChild("sliders", ImVec2(0, 3.3f * rowH));
    for (int i = 0; i < count; ++i) {
        ImGui::PushID(i);
        if (i) flow(stripW);
        slider(s, levelOf(mix, i), stripW - knobW,
               (stripW > 10.5f * s.px ? "Track " : "") + std::to_string(i + 1) + ":  " +
                   (mix.audible(i, count) ? decibelText(mix.trackLevelDb(i)) : "muted"),
               meterOf(engine.tracks().track(i).peak()));
        const ImVec2 low(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y);
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(low.x, low.y - 0.2f * s.px), ImVec2(ImGui::GetItemRectMax().x, low.y), packColor(trackColor(s, engine, i)), 0.1f * s.px);
        ImGui::SameLine(0, 0.3f * s.px);
        miniKnob(s, panOf(mix, i));
        ImGui::PopID();
    }
    if (scrolls) ImGui::EndChild();
    else flow(masterW);
    ImGui::PushID("master");
    slider(s, masterOf(mix), masterW - 6.8f * s.px, "Master:  " + (engine.muted() ? "muted" : decibelText(mix.masterDb())), meterOf(state.outputLevel));
    ImGui::SameLine(0, 0.3f * s.px);
    muteAll(s, engine, ImVec2(1.9f * s.px, ImGui::GetItemRectSize().y));
    ImGui::PopID();
    ImGui::SameLine(0, 0.4f * s.px);
    limitLight(s, mix.limiting());
}

}  // namespace

void drawMixer(const Style& s, PanelState& state, AudioEngine& engine, const PresetStore& presets, bool tall) {
    state.outputLevel = std::max(engine.takeOutputPeak(), state.outputLevel * std::exp(-6.f * ImGui::GetIO().DeltaTime));
    const float gap = 0.35f * s.px, all = ImGui::GetContentRegionAvail().x, room = all - 7.8f * s.px;
    const float count = static_cast<float>(engine.tracks().trackCount());
    Recorder* tape = engine.recorder();
    // The recorder stands beside the faders if they leave it enough room, and else below them.
    const float tapeMin = 24.f * s.px;
    const auto stripFor = [&](float space) { return std::min(kStripMax * s.px, space / count - gap); };
    const bool beside = tape && tall && stripFor(room - tapeMin - s.px) >= kStripMin * s.px;
    const float width = stripFor(beside ? room - tapeMin - s.px : room);
    if (tall && width < kStripMin * s.px && room > 4.f * (kStripMin + 0.65f) * s.px) {
        drawManyStrips(s, state, engine, presets);
    } else if (!tall || width < kStripMin * s.px) {
        drawSliders(s, state, engine);
    } else {
        const ImVec2 o = ImGui::GetCursorScreenPos();
        drawStrips(s, engine, presets, width);
        drawMasterStrip(s, state, engine, ImVec2(o.x + count * (width + gap) + 0.4f * s.px, o.y));
        ImGui::SetCursorScreenPos(o);
        ImGui::Dummy(ImVec2(1, kStripsH * s.px));
        if (beside) {
            const float x = count * (width + gap) + 0.4f * s.px + kMasterW * s.px + 2 * gap;
            ImGui::SetCursorScreenPos(ImVec2(o.x + x, o.y));
            drawTape(s, state, engine, std::min(all - x, 60.f * s.px), true);
            ImGui::SetCursorScreenPos(o);
            ImGui::Dummy(ImVec2(1, kTapeH * s.px));
        }
    }
    if (tape && !beside) drawTape(s, state, engine, all, false);
}

}  // namespace synth::ui
