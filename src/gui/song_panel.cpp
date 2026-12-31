// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/song_panel.h"

#include "core/param_text.h"
#include "gui/keys.h"
#include "gui/mic_panel.h"
#include "gui/sound_editor.h"
#include "gui/tracks.h"
#include "gui/preset_menus.h"

#include <algorithm>
#include <cmath>

namespace synth::ui {
namespace {

constexpr float kLaneH = 2.1f, kRulerH = 1.5f, kNameW = 9.f, kLaneGap = 0.2f;  // in ems
constexpr float kLeastBar = 0.55f, kMostBar = 8.f;                            // width of a bar, in ems

std::string sourceName(int source) { return source == kSongSequencer ? "Seq" : loopName(source); }

std::string barsText(int bars) { return std::to_string(bars) + (bars == 1 ? " bar" : " bars"); }

/// Bars that a new block gets: once through what it plays.
int naturalBars(Track& track, int source) {
    if (source < kLoopSlots) return kLoopBars[track.looper().barsChoice(source)];
    const Sequencer& seq = track.seq();
    return std::max(1, static_cast<int>(std::ceil(seq.length() * kStepRateBeats[seq.choice(Sequencer::PRate)] / 4.0 - 1.0e-9)));
}

/// Each loop has a color of its own, so that the form of a song can be seen from afar.
const CardColors& colorsOf(const Theme& t, int source) {
    constexpr std::array<CardKind, 9> kKinds{CardKind::Filter, CardKind::Source,    CardKind::Modulator, CardKind::Effect, CardKind::Level,
                                             CardKind::Note,   CardKind::Filter,    CardKind::Source,    CardKind::Note};
    return t.card(kKinds[static_cast<std::size_t>(std::clamp(source, 0, 8))]);
}

/// What the block plays, as small lines: the loop again and again, or the pattern's rhythm.
void contents(const Style& s, Track& track, const SongBlock& block, ImVec2 a, ImVec2 b, ImU32 ink) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float bar = (b.x - a.x) / static_cast<float>(block.length), line = std::max(1.f, 0.12f * s.px);
    const int every = naturalBars(track, block.source);
    int budget = 1500;  // of lines; more than that can't be told apart anyway
    if (block.source == kSongSequencer) {
        const Sequencer& seq = track.seq();
        const float step = bar * static_cast<float>(kStepRateBeats[seq.choice(Sequencer::PRate)]) / 4.f;
        const float turn = step * static_cast<float>(seq.length());
        if (step < 1.5f) return;
        for (float x = a.x; x < b.x - 0.5f; x += turn)
            for (int i = 0; i < seq.length() && x + step * static_cast<float>(i) < b.x - 1.f && budget > 0; ++i, --budget)
                if (seq.step(i).on) dl->AddRectFilled(ImVec2(x + step * static_cast<float>(i), b.y - 2 * line), ImVec2(std::min(b.x, x + step * (static_cast<float>(i) + 0.7f)), b.y - line), ink);
        return;
    }
    if (track.mic().on()) {
        const TakePtr take = track.mic().takes().get(block.source);
        if (!take) return;
        // A take has the length that it had at its own tempo.
        const double bars = static_cast<double>(take->frames()) / static_cast<double>(take->rate()) * static_cast<double>(take->bpm()) / 240.0;
        for (int from = 0; from < block.length; from += every) {
            const float x = a.x + bar * static_cast<float>(from), to = std::min(b.x, x + bar * static_cast<float>(every));
            waveform(*take, ImVec2(x, a.y), ImVec2(to, b.y), 0.0, static_cast<double>((to - x) / bar) / bars, ink);
        }
        return;
    }
    const std::vector<LoopNote> notes = track.looper().notes(block.source);
    int low = 127, high = 0;
    for (const LoopNote& n : notes) {
        low = std::min<int>(low, n.note);
        high = std::max<int>(high, n.note);
    }
    const float range = static_cast<float>(std::max(12, high - low)), tick = bar / (4.f * kLoopTicks);
    for (int from = 0; from < block.length; from += every)
        for (const LoopNote& n : notes) {
            if (n.start >= every * 4 * kLoopTicks || budget-- <= 0) continue;
            const float x = a.x + bar * static_cast<float>(from) + tick * static_cast<float>(n.start);
            if (x >= b.x) continue;
            const float y = b.y - line - (b.y - a.y - 2 * line) * static_cast<float>(n.note - low) / range;
            dl->AddRectFilled(ImVec2(x, y - line * 0.5f), ImVec2(std::clamp(x + tick * static_cast<float>(n.length), x + 1.f, b.x), y + line * 0.5f), ink);
        }
}

struct Timeline {
    ImVec2 origin;  // where bar 1 of the first lane begins, on the screen
    float bar;      // width of a bar
    float lane;     // height of a lane with the gap below it
    int barAt(float x) const { return static_cast<int>(std::floor((x - origin.x) / bar)); }
    ImVec2 at(int track, int bars) const {
        return ImVec2(origin.x + bar * static_cast<float>(bars), origin.y + lane * static_cast<float>(track));
    }
};

void drawBlock(const Style& s, Track& track, const SongBlock& block, const Timeline& t, int lane, bool selected, float strength) {
    const CardColors& c = colorsOf(s.theme, block.source);
    const ImVec2 a = t.at(lane, block.start), b(a.x + t.bar * static_cast<float>(block.length) - 1.f, a.y + kLaneH * s.px);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float round = 0.25f * s.px;
    dl->AddRectFilled(a, b, packColor(c.fill), round);
    dl->AddRectFilled(a, b, packColor(c.title, 0.22f * strength), round);
    dl->PushClipRect(a, b, true);
    contents(s, track, block, ImVec2(a.x, a.y + 0.35f * s.px), ImVec2(b.x, b.y - 0.25f * s.px), packColor(c.title, 0.75f * strength));
    dl->PopClipRect();
    dl->AddRect(a, b, packColor(selected ? s.theme.accent : c.border), round, 0, std::max(1.f, (selected ? 0.14f : 0.07f) * s.px));
    const std::string name = sourceName(block.source);
    const float w = s.small->CalcTextSizeA(s.small->FontSize, FLT_MAX, 0.f, name.c_str()).x + 0.5f * s.px;
    if (b.x - a.x < w) return;
    dl->AddRectFilled(ImVec2(a.x + 1.f, a.y + 1.f), ImVec2(a.x + w, a.y + 1.15f * s.px), packColor(c.fill, 0.9f), round);
    textAt(s.small, ImVec2(a.x + 0.25f * s.px, a.y + 0.1f * s.px), w, 0.f, packColor(c.title), name);
}

void blockMenu(PanelState& state, Song& song, Track& track, int lane, const SongBlock& block) {
    if (!ImGui::BeginPopup("block")) return;
    const SongBlocks all = song.lane(lane).blocks(), rest = without(all, block);
    const auto put = [&](const SongBlock& changed) {
        if (const auto next = withBlock(rest, changed)) song.lane(lane).set(*next);
    };
    ImGui::TextDisabled("Plays");
    for (int k = 0; k <= kSongSequencer; ++k) {
        if (k == kSongSequencer && track.mic().on()) continue;
        const bool empty = k < kLoopSlots && !track.loopFilled(k);
        if (k < kLoopSlots && empty && k != block.source && k != track.looper().slot()) continue;
        const std::string name = k == kSongSequencer ? "The sequencer" : std::string("Loop ") + loopName(k) + (empty ? " (empty)" : "");
        if (ImGui::MenuItem(name.c_str(), nullptr, k == block.source)) put({block.start, block.length, k});
    }
    ImGui::Separator();
    const int room = freeBars(all, block.end());
    if (ImGui::MenuItem("Play it again right after", nullptr, false, room >= block.length)) {
        if (const auto next = withBlock(all, {block.end(), block.length, block.source})) song.lane(lane).set(*next);
    }
    const int end = std::min(block.end() + room, std::max(song.end(Song::kLanes), block.end()));
    if (ImGui::MenuItem("Stretch it to the next block, or the end", nullptr, false, end > block.end())) put({block.start, end - block.start, block.source});
    if (track.mic().on() && ImGui::MenuItem("Edit the sound…", nullptr, false, track.loopFilled(block.source))) editTake(state, lane, block.source);
    if (ImGui::MenuItem("Delete", "Del")) {
        song.lane(lane).set(rest);
        state.songBlock.reset();
    }
    ImGui::EndPopup();
}

/// One block that is there already: select, move, copy, stretch, or its menu.
void editBlock(const Style& s, PanelState& state, AudioEngine& engine, const Timeline& t, int lane, const SongBlock& block) {
    Song& song = engine.song();
    Track& track = engine.tracks().track(lane);
    const ImVec2 a = t.at(lane, block.start);
    const float width = t.bar * static_cast<float>(block.length);
    ImGui::SetCursorScreenPos(a);
    ImGui::InvisibleButton("block", ImVec2(std::max(2.f, width - 1.f), kLaneH * s.px));
    const float edge = std::min(0.6f * s.px, width * 0.3f), mouse = ImGui::GetMousePos().x;
    const bool onEdge = mouse > a.x + width - edge;
    if (ImGui::IsItemActivated()) {
        state.songDrag = PanelState::SongDrag{lane, block, onEdge, t.barAt(mouse) - block.start};
        state.songBlock = {lane, block};
        engine.tracks().setSelected(lane);
        if (block.source < kLoopSlots) track.looper().select(block.source);  // so that it can be seen, heard and changed
    }
    if (ImGui::IsItemHovered() && onEdge) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
        state.songBlock = {lane, block};
        ImGui::OpenPopup("block");
    }
    if (!ImGui::IsItemActive())
        hint((block.source == kSongSequencer ? "The sequencer" : "Loop " + sourceName(block.source)) + ", bars " + std::to_string(block.start + 1) + " to " +
             std::to_string(block.end()) + "\n\nDrag: move it (" SYNTH_CTRL ": copy)\nDrag the right edge: longer or shorter\nRight-click: more");
    explain(s, "song.block");
    const bool selected = state.songBlock && state.songBlock->first == lane && state.songBlock->second == block;
    const bool moving = state.songDrag && ImGui::IsMouseDragging(0) && state.songDrag->track == lane && state.songDrag->block == block;
    drawBlock(s, track, block, t, lane, selected, moving && !ImGui::GetIO().KeyCtrl ? 0.35f : 1.f);
    blockMenu(state, song, track, lane, block);
}

/// Show where a dragged block would go, and put it there when the mouse lets go.
void followDrag(const Style& s, PanelState& state, AudioEngine& engine, const Timeline& t) {
    if (!state.songDrag) return;
    const PanelState::SongDrag d = *state.songDrag;
    const bool dragged = ImGui::GetIO().MouseDragMaxDistanceSqr[0] > ImGui::GetIO().MouseDragThreshold * ImGui::GetIO().MouseDragThreshold;
    Song& song = engine.song();
    const bool copy = !d.stretch && ImGui::GetIO().KeyCtrl;
    const SongBlocks all = song.lane(d.track).blocks(), rest = copy ? all : without(all, d.block);
    SongBlock to = d.block;
    const float x = ImGui::GetMousePos().x;
    if (d.stretch) to.length = std::clamp(static_cast<int>(std::lround((x - t.at(d.track, d.block.start).x) / t.bar)), 1, std::max(1, freeBars(rest, d.block.start)));
    else to.start = std::clamp(t.barAt(x) - d.grab, 0, kSongBars - d.block.length);
    const auto next = withBlock(rest, to);
    if (dragged && !(to == d.block)) {
        drawBlock(s, engine.tracks().track(d.track), to, t, d.track, true, next ? 1.f : 0.3f);
        if (!next) {
            const ImVec2 a = t.at(d.track, to.start);
            ImGui::GetWindowDrawList()->AddRect(a, ImVec2(a.x + t.bar * static_cast<float>(to.length), a.y + kLaneH * s.px), packColor(s.theme.record), 0.25f * s.px, 0, 0.15f * s.px);
        }
    }
    if (ImGui::IsMouseDown(0)) return;
    if (dragged && next) {
        song.lane(d.track).set(*next);
        state.songBlock = {d.track, to};
    }
    state.songDrag.reset();
}

/// The free part of a lane: a click puts the track's loop there.
void emptyLane(const Style& s, PanelState& state, AudioEngine& engine, const Timeline& t, int lane, int bars) {
    Track& track = engine.tracks().track(lane);
    const ImVec2 a = t.at(lane, 0);
    ImGui::SetCursorScreenPos(a);
    ImGui::SetNextItemAllowOverlap();
    const bool clicked = ImGui::InvisibleButton("lane", ImVec2(t.bar * static_cast<float>(bars), kLaneH * s.px));
    const bool hot = ImGui::IsItemHovered() && !state.songDrag;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, ImVec2(a.x + t.bar * static_cast<float>(bars), a.y + kLaneH * s.px), packColor(s.theme.graph));
    for (int k = 0; k < bars; ++k) {
        if (t.bar < 1.2f * s.px && k % 4) continue;
        const float x = t.at(lane, k).x;
        dl->AddLine(ImVec2(x, a.y), ImVec2(x, a.y + kLaneH * s.px), packColor(s.theme.graphGrid, k % 4 ? 0.5f : 1.f));
    }
    explain(s, "song.lane");
    const SongBlocks blocks = engine.song().lane(lane).blocks();
    // A click counts where the mouse went down. That may have been on a block, if the mouse was very quick.
    const float mouse = ImGui::IsItemActive() || clicked ? ImGui::GetIO().MouseClickedPos[0].x : ImGui::GetMousePos().x;
    const int bar = t.barAt(mouse), room = freeBars(blocks, bar);
    // A loop that has nothing in it is a poor thing to place when the sequencer has a pattern.
    const bool pattern = !track.mic().on() && track.looper().size() == 0 && track.seq().usedSteps() > 0;
    const int source = pattern ? kSongSequencer : track.looper().slot();
    const SongBlock added{bar, std::min(room, naturalBars(track, source)), source};
    if (hot && room > 0) {
        drawBlock(s, track, added, t, lane, false, 0.35f);
        hint("Click: play " + (pattern ? std::string("the sequencer") : "loop " + sourceName(source)) + " here, from bar " + std::to_string(bar + 1) + ", for " + barsText(added.length) +
             ".\n\nChoose another loop with the letter on the track.");
    }
    if (!clicked || room <= 0) return;
    if (const auto next = withBlock(blocks, added)) {
        engine.song().lane(lane).set(*next);
        engine.song().setOn(true);
        engine.tracks().setSelected(lane);
        state.songBlock = {lane, added};
    }
}

/// Bar numbers. A click plays from there, or marks where Play begins.
void ruler(const Style& s, AudioEngine& engine, const Timeline& t, int bars) {
    const ImVec2 a(t.origin.x, t.origin.y - kRulerH * s.px);
    ImGui::SetCursorScreenPos(a);
    const bool clicked = ImGui::InvisibleButton("ruler", ImVec2(t.bar * static_cast<float>(bars), kRulerH * s.px));
    const int bar = std::clamp(t.barAt(ImGui::GetMousePos().x), 0, kSongBars - 1);
    if (ImGui::IsItemHovered()) hint("Click: play from bar " + std::to_string(bar + 1) + ". While everything stands still, Play will begin there.");
    explain(s, "song.ruler");
    if (clicked) {
        engine.song().setStartBar(bar);
        if (engine.song().on() && engine.clock().playing()) engine.clock().playFrom(4.0 * bar);
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // As many numbers as fit without touching.
    int every = 1;
    while (t.bar * static_cast<float>(every) < 2.4f * s.px) every *= every == 1 ? 4 : 2;
    for (int k = 0; k < bars; k += every)
        textAt(s.small, ImVec2(t.at(0, k).x + 0.2f * s.px, a.y + 0.2f * s.px), t.bar * static_cast<float>(every), 0.f, packColor(s.theme.muted), std::to_string(k + 1));
    const int start = engine.song().startBar();
    if (start > 0) {
        const float x = t.at(0, start).x, r = 0.35f * s.px;
        dl->AddTriangleFilled(ImVec2(x - r, a.y), ImVec2(x + r, a.y), ImVec2(x, a.y + 1.6f * r), packColor(s.theme.modulation));
    }
}

void controls(const Style& s, PanelState& state, AudioEngine& engine) {
    Song& song = engine.song();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Play the song");
    ImGui::SameLine();
    if (toggle(s, "song", song.on())) song.setOn(!song.on());
    hint(song.on() ? "Tracks play what lies on their lanes. Off: loops and sequencers play by their own switches."
                   : "On: tracks play what lies on their lanes, and stop at the end.");
    mappable(s, "song.on");
    flow(buttonWidth("«"));
    if (button(s, "«##song")) {
        song.setStartBar(0);
        if (song.on() && engine.clock().playing()) engine.clock().playFrom(0.0);
    }
    hint("Back to bar 1.");
    explain(s, "song.ruler");
    flow(buttonWidth("Repeat"));
    if (button(s, "Repeat", song.repeats())) song.setRepeats(!song.repeats());
    hint(song.repeats() ? "At the end, the song starts over." : "At the end, the song stops.");
    mappable(s, "song.repeat");
    if (engine.recorder()) {
        const bool recording = engine.recordingSong();
        flow(buttonWidth("● Record the song"));
        ImGui::BeginDisabled(!recording && song.end(engine.tracks().trackCount()) == 0);
        if (litButton(s, recording ? "■ Stop recording##song" : "● Record the song", recording, s.theme.record, s.theme.onRecord)) engine.recordSong(!recording);
        ImGui::EndDisabled();
        hint(recording ? "Recording. It stops by itself when the song is over and its last echo is gone."
                       : "Play the song from bar 1 and record it into a WAV file. It stops by itself at the end.");
        mappable(s, "song.record");
    }
    flow(2 * buttonWidth("−") + 0.3f * s.px);
    if (button(s, "−##zoom")) state.songZoom = std::max(kLeastBar, state.songBarW / 1.5f);
    hint("See more bars.");
    explain(s, "song.zoom");
    ImGui::SameLine(0, 0.2f * s.px);
    if (button(s, "+##zoom")) state.songZoom = std::min(kMostBar, state.songBarW * 1.5f);
    hint("Make the bars wider.");
    explain(s, "song.zoom");
    flow(buttonWidth("Fit"));
    if (button(s, "Fit", state.songZoom <= 0.f)) state.songZoom = 0.f;
    hint("Always show the whole song.");
    explain(s, "song.zoom");
    flow(buttonWidth("Clear…"));
    if (button(s, "Clear…")) ImGui::OpenPopup("clear song");
    hint("Take all blocks off the timeline. The loops stay.");
    explain(s, "song.clear");
    if (ImGui::BeginPopup("clear song")) {
        if (ImGui::MenuItem("Take all blocks off the timeline")) {
            for (int t = 0; t < Song::kLanes; ++t) song.lane(t).set({});
            state.songBlock.reset();
        }
        ImGui::EndPopup();
    }
}

}  // namespace

std::string songTime(int bars, float bpm) {
    const int seconds = static_cast<int>(std::lround(static_cast<double>(bars) * 240.0 / static_cast<double>(std::max(1.f, bpm))));
    const std::string rest = std::to_string(seconds % 60);
    return std::to_string(seconds / 60) + ":" + (rest.size() < 2 ? "0" : "") + rest;
}

std::string songNote(AudioEngine& engine) {
    const int bars = engine.song().end(engine.tracks().trackCount());
    if (bars == 0) return "Click on a lane to put a track's loop there";
    return std::string(engine.song().on() ? "On, " : "Off, ") + barsText(bars) + ", " + songTime(bars, engine.clock().bpm());
}

void drawSong(const Style& s, PanelState& state, AudioEngine& engine, const PresetStore& presets) {
    Song& song = engine.song();
    TrackManager& tracks = engine.tracks();
    const int count = tracks.trackCount();
    const ImVec2 top = ImGui::GetCursorScreenPos();
    controls(s, state, engine);

    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float all = ImGui::GetContentRegionAvail().x, nameW = std::min(kNameW * s.px, all * 0.3f), lane = (kLaneH + kLaneGap) * s.px;
    const float viewW = all - nameW, gridH = kRulerH * s.px + lane * static_cast<float>(count);
    // Some empty bars stay in view behind the end, so that there is always room to go on.
    const int end = song.end(count), wanted = std::max(16, end + 4);
    state.songBarW = state.songZoom > 0.f ? state.songZoom : std::clamp(viewW / s.px / static_cast<float>(wanted), kLeastBar, kMostBar);
    const float bar = state.songBarW * s.px;
    const int bars = std::min(kSongBars, std::max(wanted, static_cast<int>(viewW / bar)));

    for (int v = 0; v < count; ++v) {
        ImGui::PushID(v);
        ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + kRulerH * s.px + lane * static_cast<float>(v)));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool selected = tracks.selectedIndex() == v;
        if (ImGui::InvisibleButton("name", ImVec2(nameW - 0.4f * s.px, kLaneH * s.px))) tracks.setSelected(v);
        hint("Show track " + std::to_string(v + 1) + " below.");
        explain(s, "select");
        const float y = p.y + (kLaneH * s.px - s.small->FontSize) * 0.5f;
        ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + 0.3f * s.px, p.y + kLaneH * s.px), packColor(trackColor(s, engine, v)), 0.1f * s.px);
        textAt(s.bold, ImVec2(p.x + 0.55f * s.px, p.y + (kLaneH * s.px - s.bold->FontSize) * 0.5f), s.px, 0.f, packColor(selected ? s.theme.accent : s.theme.text), std::to_string(v + 1));
        textAt(s.small, ImVec2(p.x + 1.6f * s.px, y), nameW - 2.1f * s.px, 0.f, packColor(s.theme.text), presets.shownName(engine, v));
        ImGui::PopID();
    }

    ImGui::SetCursorScreenPos(ImVec2(o.x + nameW, o.y));
    ImGui::SetNextWindowContentSize(ImVec2(bar * static_cast<float>(bars), 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    const float scrollbar = bar * static_cast<float>(bars) > viewW + 1.f ? ImGui::GetStyle().ScrollbarSize : 0.f;
    // The wheel moves the page, as everywhere.
    ImGui::BeginChild("timeline", ImVec2(viewW, gridH + scrollbar), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    const ImVec2 inside = ImGui::GetCursorScreenPos();
    const Timeline t{ImVec2(inside.x, inside.y + kRulerH * s.px), bar, lane};
    ruler(s, engine, t, bars);
    for (int v = 0; v < count; ++v) {
        ImGui::PushID(v);
        emptyLane(s, state, engine, t, v, bars);
        const SongBlocks blocks = song.lane(v).blocks();
        for (const SongBlock& b : blocks) {
            ImGui::PushID(b.start);
            editBlock(s, state, engine, t, v, b);
            ImGui::PopID();
        }
        ImGui::PopID();
    }
    followDrag(s, state, engine, t);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float bottom = t.origin.y + lane * static_cast<float>(count);
    if (!song.on()) dl->AddRectFilled(t.origin, ImVec2(t.origin.x + bar * static_cast<float>(bars), bottom), packColor(s.theme.background, 0.35f));
    if (end > 0) {
        const float x = t.at(0, end).x;
        dl->AddLine(ImVec2(x, t.origin.y - 0.5f * s.px), ImVec2(x, bottom), packColor(s.theme.muted), std::max(1.f, 0.1f * s.px));
    }
    if (const double beat = engine.clock().position(); beat >= 0.0 && song.on()) {
        const float x = t.origin.x + bar * static_cast<float>(beat / 4.0);
        dl->AddLine(ImVec2(x, t.origin.y - kRulerH * s.px), ImVec2(x, bottom), packColor(s.theme.accent), std::max(1.5f, 0.12f * s.px));
        // Turn the page when the line leaves it.
        const float seen = x - inside.x - ImGui::GetScrollX();
        if (scrollbar > 0.f && !ImGui::IsMouseDown(0) && (seen < 0.f || seen > viewW)) ImGui::SetScrollX(std::max(0.f, x - inside.x - 0.1f * viewW));
    }
    const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
    ImGui::EndChild();
    explain(s, "song", top, ImVec2(o.x + all, o.y + gridH + scrollbar));
    if (state.songBlock && hovered && !ImGui::GetIO().WantTextInput && (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false))) {
        song.lane(state.songBlock->first).set(without(song.lane(state.songBlock->first).blocks(), state.songBlock->second));
        state.songBlock.reset();
    }
}

void followSongRecording(PanelState& state, AudioEngine& engine) {
    TrackManager& tracks = engine.tracks();
    const double beat = engine.clock().position();
    for (int v = 0; v < kMaxTracks; ++v) {
        const Looper& loop = tracks.track(v).looper();
        const MicPart& mic = tracks.track(v).mic();
        const std::pair<int, int> now{loop.slot(), mic.on() ? mic.recordings() : loop.size()};
        std::pair<int, int>& before = state.loopSizes[static_cast<std::size_t>(v)];
        const bool grew = now.first == before.first && now.second > before.second;
        before = now;
        if (!grew || beat < 0.0 || !engine.song().on() || !loop.recording() || !(loop.filling() || mic.on())) continue;
        // Aligned like the loop itself, which counts its rounds from bar 1.
        const int length = kLoopBars[loop.barsChoice(loop.slot())], start = static_cast<int>(beat / 4.0) / length * length;
        if (const auto next = withBlock(engine.song().lane(v).blocks(), {start, length, loop.slot()})) engine.song().lane(v).set(*next);
    }
}

void loopMenu(const Style& s, Track& track, float width) {
    Looper& loop = track.looper();
    const bool mic = track.mic().on();
    const auto describe = [&](int k) {
        if (const TakePtr take = mic ? track.mic().takes().get(k) : nullptr)
            return std::string(loopName(k)) + "   " + kLoopBarNames[loop.barsChoice(k)] + ", " + takeTime(*take);
        const int notes = mic ? 0 : loop.size(k);
        return std::string(loopName(k)) + (notes == 0 ? "   empty" : "   " + std::string(kLoopBarNames[loop.barsChoice(k)]) + ", " + std::to_string(notes) + (notes == 1 ? " note" : " notes"));
    };
    ImGui::SetNextItemWidth(width);
    const bool open = ImGui::BeginCombo("##loop", loopName(loop.slot()), ImGuiComboFlags_HeightLarge);
    if (open) {
        ImGui::TextDisabled("Loop");
        for (int k = 0; k < kLoopSlots; ++k)
            if (ImGui::Selectable(describe(k).c_str(), k == loop.slot())) loop.select(k);
        int spare = 0;
        while (spare < kLoopSlots && (track.loopFilled(spare) || spare == loop.slot())) ++spare;
        ImGui::Separator();
        ImGui::BeginDisabled(spare == kLoopSlots || !track.loopFilled(loop.slot()));
        const std::string copy = "Copy it to " + std::string(spare < kLoopSlots ? loopName(spare) : "…") + ", to make a variation";
        if (ImGui::Selectable(copy.c_str())) {
            loop.setLength(spare, loop.barsChoice(loop.slot()), loop.quantizeChoice(loop.slot()));
            if (mic) track.mic().takes().set(spare, track.mic().takes().get(loop.slot()));
            else loop.setNotes(spare, loop.notes());
            loop.select(spare);
        }
        ImGui::EndDisabled();
        if (mic && track.mic().takes().hasBefore(loop.slot()) && ImGui::Selectable("Bring back the take before this one")) track.mic().takes().bringBack(loop.slot());
        ImGui::EndCombo();
    }
    if (!open) hint("Which loop this is. Each track has eight, A to H, for example one for the verse and one for the chorus. Put them together on the Song timeline.");
    explain(s, "loop.slot");
}

}  // namespace synth::ui
