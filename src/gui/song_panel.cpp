// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/song_panel.h"

#include "core/param_text.h"
#include "gui/fader_lanes.h"
#include "gui/keys.h"
#include "gui/mic_panel.h"
#include "gui/sound_editor.h"
#include "gui/tracks.h"
#include "gui/preset_menus.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <utility>

namespace synth::ui {
namespace {

constexpr float kLaneH = 2.1f, kFaderLaneH = 3.4f, kRulerH = 1.7f, kNameW = 9.f, kLaneGap = 0.2f, kMargin = 0.65f;  // in ems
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
    float height;   // and without
    int barAt(float x) const { return static_cast<int>(std::floor((x - origin.x) / bar)); }
    ImVec2 at(int track, int bars) const {
        return ImVec2(origin.x + bar * static_cast<float>(bars), origin.y + lane * static_cast<float>(track));
    }
};

/// The curve of the fades, with what they take away in the dark, and a line for the level.
void drawFades(const Style& s, const SongBlock& block, ImVec2 a, ImVec2 b, ImU32 ink) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float step = (b.x - a.x) / static_cast<float>(kSixteenths * block.length), h = b.y - a.y, line = std::max(1.2f, 0.09f * s.px);
    const auto fade = [&](float from, float to, bool out) {
        if (to - from < 2.f) return;
        constexpr int kPieces = 14;
        ImVec2 last{};
        for (int i = 0; i <= kPieces; ++i) {
            const float t = static_cast<float>(i) / kPieces;
            const ImVec2 p(lerp(from, to, t), b.y - h * fadeGain(out ? 1.f - t : t));
            if (i > 0) {
                dl->AddQuadFilled(ImVec2(last.x, a.y), ImVec2(p.x, a.y), p, last, packColor(s.theme.graph, 0.6f));
                dl->AddLine(last, p, ink, line);
            }
            last = p;
        }
    };
    const ImDrawListFlags flags = dl->Flags;
    dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;  // or stripes would show where the pieces meet
    fade(a.x, a.x + step * static_cast<float>(block.shape.fadeIn), false);
    fade(b.x - step * static_cast<float>(block.shape.fadeOut), b.x, true);
    dl->Flags = flags;
}

/// What else the block does to its sound, in short.
std::string shapeText(const ClipShape& shape) {
    std::string out;
    if (shape.levelDb != 0.f) out += "  " + decibelText(shape.levelDb);
    if (shape.filterFrom != 0.f || shape.filterTo != 0.f) out += "  filter";
    if (shape.panFrom != 0.f || shape.panTo != 0.f) out += "  pan";
    return out;
}

void drawBlock(const Style& s, Track& track, const SongBlock& block, const Timeline& t, int lane, bool selected, float strength) {
    const CardColors& c = colorsOf(s.theme, block.source);
    const ImVec2 a = t.at(lane, block.start), b(a.x + t.bar * static_cast<float>(block.length) - 1.f, a.y + t.height);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float round = 0.25f * s.px;
    dl->AddRectFilled(a, b, packColor(c.fill), round);
    dl->AddRectFilled(a, b, packColor(c.title, 0.22f * strength), round);
    dl->PushClipRect(a, b, true);
    contents(s, track, block, ImVec2(a.x, a.y + 0.35f * s.px), ImVec2(b.x, b.y - 0.25f * s.px), packColor(c.title, 0.75f * strength));
    drawFades(s, block, a, b, packColor(c.title, strength));
    dl->PopClipRect();
    dl->AddRect(a, b, packColor(selected ? s.theme.accent : c.border), round, 0, std::max(1.f, (selected ? 0.14f : 0.07f) * s.px));
    const auto widthOf = [&](const std::string& text) { return s.small->CalcTextSizeA(s.small->FontSize, FLT_MAX, 0.f, text.c_str()).x + 0.5f * s.px; };
    std::string name = sourceName(block.source) + shapeText(block.shape);
    if (b.x - a.x < widthOf(name)) name = sourceName(block.source);
    const float w = widthOf(name);
    if (b.x - a.x < w) return;
    // Where there is room, the name leaves the corner to the handle of the fade.
    const float x = b.x - a.x > w + 3.f * s.px ? a.x + 0.95f * s.px : a.x;
    dl->AddRectFilled(ImVec2(x + 1.f, a.y + 1.f), ImVec2(x + w, a.y + 1.15f * s.px), packColor(c.fill, 0.9f), round);
    textAt(s.small, ImVec2(x + 0.25f * s.px, a.y + 0.1f * s.px), w, 0.f, packColor(c.title), name);
}

std::string sixteenthsText(int n) {
    if (n == 0) return "none";
    if (n % kSixteenths == 0) return barsText(n / kSixteenths);
    std::array<char, 24> text{};
    std::snprintf(text.data(), text.size(), n % 4 ? "%.2f beats" : "%.0f beats", static_cast<double>(n) / 4.0);
    return n == 4 ? "1 beat" : text.data();
}
std::string filterText(float v) {
    const long percent = std::lround(100.f * std::fabs(v));
    return percent == 0 ? "open" : std::to_string(percent) + (v < 0.f ? "% dark" : "% thin");
}
std::string panText(float v) {
    const long percent = std::lround(100.f * std::fabs(v));
    return percent == 0 ? "middle" : std::to_string(percent) + (v < 0.f ? "% left" : "% right");
}

/// The sliders for what happens to the block while it plays.
void shapeMenu(const Style& s, const SongBlock& block, const std::function<void(const ClipShape&)>& set) {
    const ClipShape& shape = block.shape;
    const float all = static_cast<float>(kSixteenths * block.length);
    const ParamInfo in{"fade.in", "Fade in", 0, all, 0, "", ParamCurve::Linear, false, 1}, out{"fade.out", "Fade out", 0, all, 0, "", ParamCurve::Linear, false, 1};
    static const ParamInfo level{"clip.level", "Level", kClipLeastDb, kClipMostDb, 0, "dB", ParamCurve::Linear, false, 0.5f};
    static const std::array<ParamInfo, 4> ways{{{"filter.from", "Filter at the start", -1, 1, 0, "", ParamCurve::Linear, false}, {"filter.to", "Filter at the end", -1, 1, 0, "", ParamCurve::Linear, false},
                                                {"pan.from", "Pan at the start", -1, 1, 0, "", ParamCurve::Linear, false}, {"pan.to", "Pan at the end", -1, 1, 0, "", ParamCurve::Linear, false}}};
    const float width = 19.5f * s.px;
    const auto change = [&](auto part, float v) {
        ClipShape next = shape;
        part(next, v);
        set(next);
    };
    ImGui::TextDisabled("While it plays");
    slider(s, {in, static_cast<float>(shape.fadeIn), [&](float v) { change([&](ClipShape& c, float x) { c.fadeIn = static_cast<int>(std::lround(x)); c.fadeOut = std::min(c.fadeOut, static_cast<int>(all) - c.fadeIn); }, v); }}, width, "Fade in:  " + sixteenthsText(shape.fadeIn));
    slider(s, {out, static_cast<float>(shape.fadeOut), [&](float v) { change([&](ClipShape& c, float x) { c.fadeOut = static_cast<int>(std::lround(x)); c.fadeIn = std::min(c.fadeIn, static_cast<int>(all) - c.fadeOut); }, v); }}, width, "Fade out:  " + sixteenthsText(shape.fadeOut));
    slider(s, {level, shape.levelDb, [&](float v) { change([](ClipShape& c, float x) { c.levelDb = x; }, v); }}, width, "Level:  " + decibelText(shape.levelDb));
    ImGui::TextDisabled("Filter: dark – open – thin");
    slider(s, {ways[0], shape.filterFrom, [&](float v) { change([](ClipShape& c, float x) { c.filterFrom = x; }, v); }}, width, "Start:  " + filterText(shape.filterFrom));
    slider(s, {ways[1], shape.filterTo, [&](float v) { change([](ClipShape& c, float x) { c.filterTo = x; }, v); }}, width, "End:  " + filterText(shape.filterTo));
    ImGui::TextDisabled("Pan: left – right");
    slider(s, {ways[2], shape.panFrom, [&](float v) { change([](ClipShape& c, float x) { c.panFrom = x; }, v); }}, width, "Start:  " + panText(shape.panFrom));
    slider(s, {ways[3], shape.panTo, [&](float v) { change([](ClipShape& c, float x) { c.panTo = x; }, v); }}, width, "End:  " + panText(shape.panTo));
    if (ImGui::MenuItem("Back to normal", nullptr, false, !(shape == ClipShape{}))) set({});
}

void blockMenu(const Style& s, PanelState& state, Song& song, Track& track, int lane, const SongBlock& block) {
    if (!ImGui::BeginPopup("block")) return;
    const SongBlocks all = song.lane(lane).blocks(), rest = without(all, block);
    const auto put = [&](const SongBlock& changed) {
        if (const auto next = withBlock(rest, changed)) song.lane(lane).set(*next);
        state.songBlock = {lane, blockAt(song.lane(lane).blocks(), changed.start).value_or(changed)};
    };
    ImGui::TextDisabled("Plays");
    for (int k = 0; k <= kSongSequencer; ++k) {
        if (k == kSongSequencer && track.mic().on()) continue;
        const bool empty = k < kLoopSlots && !track.loopFilled(k);
        if (k < kLoopSlots && empty && k != block.source && k != track.looper().slot()) continue;
        const std::string name = k == kSongSequencer ? "The sequencer" : std::string("Loop ") + loopName(k) + (empty ? " (empty)" : "");
        if (ImGui::MenuItem(name.c_str(), nullptr, k == block.source)) put({block.start, block.length, k, block.shape});
    }
    ImGui::Separator();
    shapeMenu(s, block, [&](const ClipShape& shape) { put({block.start, block.length, block.source, shape}); });
    ImGui::Separator();
    const int room = freeBars(all, block.end());
    if (ImGui::MenuItem("Play it again right after", nullptr, false, room >= block.length)) {
        if (const auto next = withBlock(all, {block.end(), block.length, block.source, block.shape})) song.lane(lane).set(*next);
    }
    const int end = std::min(block.end() + room, std::max(song.end(Song::kLanes), block.end()));
    if (ImGui::MenuItem("Stretch it to the next block, or the end", nullptr, false, end > block.end())) put({block.start, end - block.start, block.source, block.shape});
    if (track.mic().on() && ImGui::MenuItem("Edit the sound…", nullptr, false, track.loopFilled(block.source))) editTake(state, lane, block.source);
    if (ImGui::MenuItem("Delete", "Del")) {
        song.lane(lane).set(rest);
        state.songBlock.reset();
    }
    ImGui::EndPopup();
}

/// Two dots on the upper edge of a block. Dragging one makes a fade longer or shorter.
void fadeHandles(const Style& s, PanelState& state, const Timeline& t, int lane, const SongBlock& block, bool shown) {
    const bool mine = state.fadeDrag && state.fadeDrag->track == lane && state.fadeDrag->block.start == block.start;
    const float width = t.bar * static_cast<float>(block.length), r = 0.32f * s.px;
    if ((!shown && !mine) || (state.songDrag && ImGui::IsMouseDragging(0)) || (width < 3.f * s.px && !mine)) return;
    const float step = t.bar / kSixteenths;
    const ImVec2 a = t.at(lane, block.start);
    for (const bool out : {false, true}) {
        // At rest they stand a little inside, so that they don't cover the edge that stretches the block.
        const float in = 0.55f * s.px, least = out ? a.x + in : a.x + in, most = a.x + width - 1.2f * s.px;
        const float x = std::clamp(out ? a.x + width - step * static_cast<float>(block.shape.fadeOut) : a.x + step * static_cast<float>(block.shape.fadeIn), least, most);
        const ImVec2 c(x, a.y + 1.3f * r);
        ImGui::SetCursorScreenPos(ImVec2(c.x - 1.5f * r, a.y));
        ImGui::InvisibleButton(out ? "fade out" : "fade in", ImVec2(3.f * r, 3.f * r));
        const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
        if (ImGui::IsItemActivated()) {
            state.fadeDrag = PanelState::FadeDrag{lane, block, out};
            state.songBlock = {lane, block};
        }
        if (hot) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        if (!ImGui::IsItemActive()) hint(out ? "Drag to the left: fade out. The block gets softer up to its end." : "Drag to the right: fade in. The block starts softly.");
        explain(s, "song.fade");
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddCircleFilled(c, r, packColor(hot ? s.theme.accent : s.theme.text), 16);
        dl->AddCircle(c, r, packColor(s.theme.graph), 16, std::max(1.f, 0.08f * s.px));
    }
}

/// Follow a fade's handle.
void followFade(PanelState& state, AudioEngine& engine, const Timeline& t) {
    if (!state.fadeDrag) return;
    PanelState::FadeDrag& d = *state.fadeDrag;
    SongLane& lane = engine.song().lane(d.track);
    const ImVec2 a = t.at(d.track, d.block.start);
    const float x = ImGui::GetMousePos().x - a.x, step = t.bar / kSixteenths;
    const int all = kSixteenths * d.block.length, grid = step >= 5.f ? 1 : 4;
    if (ImGui::IsMouseDragging(0, 2.f)) {
        const float way = d.out ? static_cast<float>(all) - x / step : x / step;
        const int length = std::clamp(static_cast<int>(std::lround(way / static_cast<float>(grid))) * grid, 0, all - (d.out ? d.block.shape.fadeIn : d.block.shape.fadeOut));
        SongBlock next = d.block;
        (d.out ? next.shape.fadeOut : next.shape.fadeIn) = length;
        if (const auto blocks = withBlock(without(lane.blocks(), d.block), next); blocks && !(next == d.block)) {
            lane.set(*blocks);
            d.block = next;
            state.songBlock = {d.track, next};
        }
        ImGui::SetTooltip("%s", ((d.out ? "Fade out: " : "Fade in: ") + sixteenthsText(length)).c_str());
    }
    if (!ImGui::IsMouseDown(0)) state.fadeDrag.reset();
}

/// One block that is there already: select, move, copy, stretch, or its menu.
void editBlock(const Style& s, PanelState& state, AudioEngine& engine, const Timeline& t, int lane, const SongBlock& block) {
    Song& song = engine.song();
    Track& track = engine.tracks().track(lane);
    const ImVec2 a = t.at(lane, block.start);
    const float width = t.bar * static_cast<float>(block.length);
    ImGui::SetCursorScreenPos(a);
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("block", ImVec2(std::max(2.f, width - 1.f), t.height));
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
             std::to_string(block.end()) + "\n\nDrag: move it (" SYNTH_CTRL ": copy)\nDrag the right edge: longer or shorter\nDrag a dot at the top: fade in or out\nRight-click: level, filter, pan and more");
    explain(s, "song.block");
    const bool selected = state.songBlock && state.songBlock->first == lane && state.songBlock->second == block;
    const bool moving = state.songDrag && ImGui::IsMouseDragging(0) && state.songDrag->track == lane && state.songDrag->block == block;
    drawBlock(s, track, block, t, lane, selected, moving && !ImGui::GetIO().KeyCtrl ? 0.35f : 1.f);
    fadeHandles(s, state, t, lane, block, selected || ImGui::IsMouseHoveringRect(a, ImVec2(a.x + width, a.y + t.height)));
    blockMenu(s, state, song, track, lane, block);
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
            ImGui::GetWindowDrawList()->AddRect(a, ImVec2(a.x + t.bar * static_cast<float>(to.length), a.y + t.height), packColor(s.theme.record), 0.25f * s.px, 0, 0.15f * s.px);
        }
    }
    if (ImGui::IsMouseDown(0)) return;
    if (dragged && next) {
        song.lane(d.track).set(*next);
        state.songBlock = {d.track, to};
    }
    state.songDrag.reset();
}

void laneGrid(const Style& s, const Timeline& t, int lane, int bars) {
    const ImVec2 a = t.at(lane, 0);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, ImVec2(a.x + t.bar * static_cast<float>(bars), a.y + t.height), packColor(s.theme.graph));
    for (int k = 0; k < bars; ++k) {
        if (t.bar < 1.2f * s.px && k % 4) continue;
        const float x = t.at(lane, k).x;
        dl->AddLine(ImVec2(x, a.y), ImVec2(x, a.y + t.height), packColor(s.theme.graphGrid, k % 4 ? 0.5f : 1.f));
    }
}

/// The free part of a lane: a click puts the track's loop there.
void emptyLane(const Style& s, PanelState& state, AudioEngine& engine, const Timeline& t, int lane, int bars) {
    Track& track = engine.tracks().track(lane);
    const ImVec2 a = t.at(lane, 0);
    ImGui::SetCursorScreenPos(a);
    ImGui::SetNextItemAllowOverlap();
    const bool clicked = ImGui::InvisibleButton("lane", ImVec2(t.bar * static_cast<float>(bars), t.height));
    const bool hot = ImGui::IsItemHovered() && !state.songDrag && !state.fadeDrag;
    laneGrid(s, t, lane, bars);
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

/// The bar numbers, and the marker: where the song is, or where Play begins. Both can be dragged.
void ruler(const Style& s, PanelState& state, AudioEngine& engine, const Timeline& t, int bars) {
    const ImVec2 a(t.origin.x, t.origin.y - kRulerH * s.px);
    ImGui::SetCursorScreenPos(a);
    ImGui::InvisibleButton("ruler", ImVec2(t.bar * static_cast<float>(bars), kRulerH * s.px));
    const bool hot = ImGui::IsItemHovered();
    const auto xOf = [&](double beat) { return t.origin.x + t.bar * static_cast<float>(beat / 4.0); };
    const float mouse = ImGui::GetMousePos().x, here = xOf(engine.songPlace());
    const bool onMarker = hot && std::fabs(mouse - here) < 0.7f * s.px;
    const int grid = timeStep(t.bar);
    if (ImGui::IsItemActivated()) {
        const float down = ImGui::GetIO().MouseClickedPos[0].x;
        const bool grabbed = std::fabs(down - here) < 0.7f * s.px;
        state.markerGrab = grabbed ? down - here : 0.f;
        state.markerDrag = grabbed ? engine.songPlace() : -1.0;
        state.markerChosen = true;
        state.songBlock.reset();
        state.faderKey.reset();
    }
    if (state.markerDrag) {
        const bool moved = ImGui::IsMouseDragging(0, 2.f);
        if (moved || *state.markerDrag < 0.0) {
            // A click means the bar or beat that it is in. What is dragged goes to the nearest one.
            const double step = grid / 4.0, at = static_cast<double>((mouse - state.markerGrab - t.origin.x) / t.bar) * 4.0 / step;
            state.markerDrag = std::clamp((moved ? std::round(at) : std::floor(at)) * step, 0.0, 4.0 * (kSongBars - 1));
            // While the song plays it goes on until the mouse lets go, or it would stutter.
            if (!engine.playingSong()) engine.seekSong(*state.markerDrag);
        }
        if (!ImGui::IsMouseDown(0)) {
            if (engine.playingSong() && *state.markerDrag != engine.songPlace()) engine.seekSong(*state.markerDrag);
            state.markerDrag.reset();
        } else {
            ImGui::SetTooltip("%s", placeText(faderPlace(*state.markerDrag)).c_str());
        }
    } else if (onMarker) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        hint("The marker: where the song is, and where Play begins.\n\nDrag it, or click it and use the arrow keys: a beat at a time, with Shift a bar.");
    } else if (hot) {
        hint("Click: put the marker here, at bar " + std::to_string(std::clamp(t.barAt(mouse), 0, kSongBars - 1) + 1) + ". If the song plays, it goes on from here.");
    }
    explain(s, "song.ruler");
    // As many numbers as fit without touching.
    int every = 1;
    while (t.bar * static_cast<float>(every) < 2.4f * s.px) every *= every == 1 ? 4 : 2;
    for (int k = 0; k < bars; k += every)
        textAt(s.small, ImVec2(t.at(0, k).x + 0.2f * s.px, a.y + 0.2f * s.px), t.bar * static_cast<float>(every), 0.f, packColor(s.theme.muted), std::to_string(k + 1));
}

/// The marker over everything else: a head to take it by, and a line down all lanes.
void drawMarker(const Style& s, const PanelState& state, AudioEngine& engine, const Timeline& t, float bottom) {
    const double beat = state.markerDrag.value_or(engine.songPlace());
    const float x = t.origin.x + t.bar * static_cast<float>(beat / 4.0), top = t.origin.y - kRulerH * s.px, r = (state.markerChosen ? 0.62f : 0.5f) * s.px;
    const ImU32 ink = packColor(engine.song().on() ? s.theme.accent : s.theme.muted);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddLine(ImVec2(x, top + 2.f * r), ImVec2(x, bottom), ink, std::max(1.5f, (state.markerChosen ? 0.16f : 0.11f) * s.px));
    const std::array<ImVec2, 5> head{ImVec2(x - r, top), ImVec2(x + r, top), ImVec2(x + r, top + 1.1f * r), ImVec2(x, top + 2.2f * r), ImVec2(x - r, top + 1.1f * r)};
    dl->AddConvexPolyFilled(head.data(), static_cast<int>(head.size()), ink);
    if (state.markerChosen) dl->AddPolyline(head.data(), static_cast<int>(head.size()), packColor(s.theme.text), ImDrawFlags_Closed, std::max(1.5f, 0.12f * s.px));
}

/// What the arrow keys do while the marker is selected.
void markerKeys(PanelState& state, AudioEngine& engine) {
    if (ImGui::IsMouseClicked(0) && !state.markerDrag) state.markerChosen = false;  // it was clicked somewhere else
    if (!state.markerChosen || ImGui::GetIO().WantTextInput) return;
    const double at = engine.songPlace();
    const bool bar = ImGui::GetIO().KeyShift;
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) engine.seekSong(bar ? barBefore(at) : std::ceil(at - 1.0e-6) - 1.0);
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) engine.seekSong(bar ? barAfter(at) : std::floor(at + 1.0e-6) + 1.0);
    if (ImGui::IsKeyPressed(ImGuiKey_Home, false)) engine.seekSong(0.0);
    if (ImGui::IsKeyPressed(ImGuiKey_End, false)) engine.seekSong(4.0 * engine.song().end(engine.tracks().trackCount()));
}

/// The buttons of a tape machine, and where the song is.
void transport(const Style& s, AudioEngine& engine) {
    Song& song = engine.song();
    const bool playing = engine.playingSong(), recording = engine.recordingSong();
    const double at = engine.songPlace(), end = 4.0 * song.end(engine.tracks().trackCount());
    const float gap = 0.2f * s.px;
    const auto tool = [&](const char* label, bool lit, const char* text, const char* target) {
        const bool hit = signButton(s, label, lit);
        hint(text);
        mappable(s, target);
        ImGui::SameLine(0, gap);
        return hit;
    };
    ImGui::BeginGroup();
    ImGui::BeginDisabled(recording);
    if (tool("To the beginning", false, "To the beginning.", "song.start")) engine.seekSong(0.0);
    if (tool("Back a bar", false, "Back a bar.", "song.back")) engine.seekSong(barBefore(at));
    ImGui::EndDisabled();
    ImGui::BeginDisabled(end <= 0.0);
    if (tool(playing ? "Pause the song###play song" : "Play the song###play song", playing, playing ? "Pause. Play goes on from the same place." : "Play the song from the marker.", "song.play")) engine.playSong(!playing);
    ImGui::EndDisabled();
    if (tool("Stop the song", false, "Stop, with the marker back where it was. Once more, and it goes to bar 1.", "song.stop")) engine.stopSong();
    ImGui::BeginDisabled(recording);
    if (tool("Forward a bar", false, "Forward a bar.", "song.forward")) engine.seekSong(barAfter(at));
    if (tool("To the end", false, "To the end of the last block.", "song.end")) engine.seekSong(end);
    ImGui::EndDisabled();
    if (signButton(s, "Repeat", song.repeats())) song.setRepeats(!song.repeats());
    hint(song.repeats() ? "Repeat is on: at the end, the song starts over." : "Repeat: at the end, start over instead of stopping.");
    mappable(s, "song.repeat");
    ImGui::EndGroup();

    const int place = static_cast<int>(std::floor(at + 1.0e-6)), seconds = static_cast<int>(at * 60.0 / static_cast<double>(engine.clock().bpm()));
    const std::string bars = "Bar " + std::to_string(place / 4 + 1) + "." + std::to_string(place % 4 + 1);
    const std::string time = std::to_string(seconds / 60) + (seconds % 60 < 10 ? ":0" : ":") + std::to_string(seconds % 60) + " / " + songTime(song.end(engine.tracks().trackCount()), engine.clock().bpm());
    const float barsW = 5.2f * s.px, timeW = 6.6f * s.px;
    flow(barsW + timeW);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(barsW + timeW, em::kRow * s.px));
    hint("Where the marker is: the bar and the beat, and the time of the whole song.");
    explain(s, "song.ruler");
    const float middle = p.y + 0.5f * em::kRow * s.px;
    textAt(s.bold, ImVec2(p.x, middle - 0.5f * s.bold->FontSize), barsW, 0.f, packColor(s.theme.text), bars);
    textAt(s.small, ImVec2(p.x + barsW, middle - 0.5f * s.small->FontSize), timeW, 0.f, packColor(s.theme.muted), time);
}

void controls(const Style& s, PanelState& state, AudioEngine& engine) {
    Song& song = engine.song();
    transport(s, engine);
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
    flow(ImGui::CalcTextSize("Song mode").x + 3.4f * s.px);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Song mode");
    ImGui::SameLine(0, 0.4f * s.px);
    if (toggle(s, "song", song.on())) song.setOn(!song.on());
    hint(song.on() ? "Tracks play what lies on their lanes. Off: loops and sequencers play by their own switches."
                   : "On: tracks play what lies on their lanes, and stop at the end. The song's Play button switches it on too.");
    mappable(s, "song.on");
    flow(buttonWidth("Faders"));
    if (button(s, "Faders", state.songFaders)) {
        state.songFaders = !state.songFaders;
        state.songBlock.reset();
    }
    hint(state.songFaders ? "Show the blocks again." : "Show the mixer's faders on the timeline, with their keyframes. They make a fader move by itself.");
    explain(s, "song.faders.lane");
    const char* moves = "● Record fader moves";
    flow(buttonWidth(moves));
    if (litButton(s, moves, song.recordsFaders(), s.theme.record, s.theme.onRecord)) {
        song.setRecordsFaders(!song.recordsFaders());
        if (song.recordsFaders()) song.setOn(true);
    }
    hint(song.recordsFaders() ? "On: play the song and move the faders of the mixer, here or on your controller. Keyframes remember every move. While the song stands still, a moved fader gets a keyframe at the marker."
                              : "Remember how you move the faders of the mixer while the song plays.");
    mappable(s, "song.faders");
    flow(2 * signWidth() + 0.3f * s.px);
    if (signButton(s, "Zoom out")) state.songZoom = std::max(kLeastBar, state.songBarW / 1.5f);
    hint("See more bars.");
    explain(s, "song.zoom");
    ImGui::SameLine(0, 0.2f * s.px);
    if (signButton(s, "Zoom in")) state.songZoom = std::min(kMostBar, state.songBarW * 1.5f);
    hint("Make the bars wider. From a certain width on, the marker and keyframes can stand on every beat.");
    explain(s, "song.zoom");
    flow(buttonWidth("Fit"));
    if (button(s, "Fit", state.songZoom <= 0.f)) state.songZoom = 0.f;
    hint("Always show the whole song.");
    explain(s, "song.zoom");
    flow(buttonWidth("Clear…"));
    if (button(s, "Clear…")) ImGui::OpenPopup("clear song");
    hint("Take all blocks or all keyframes off the timeline. The loops stay.");
    explain(s, "song.clear");
    if (ImGui::BeginPopup("clear song")) {
        if (ImGui::MenuItem("Take all blocks off the timeline")) {
            for (int t = 0; t < Song::kLanes; ++t) song.lane(t).set({});
            state.songBlock.reset();
        }
        if (ImGui::MenuItem("Take the keyframes off all faders")) {
            for (int i = 0; i <= kMasterFader; ++i) song.fader(i).set({});
            state.faderKey.reset();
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
    const float all = ImGui::GetContentRegionAvail().x, nameW = std::min(kNameW * s.px, all * 0.3f), laneH = (state.songFaders ? kFaderLaneH : kLaneH) * s.px, lane = laneH + kLaneGap * s.px;
    // The full mix has a fader too, but no blocks.
    const int rows = count + (state.songFaders ? 1 : 0);
    const float viewW = all - nameW, gridH = kRulerH * s.px + lane * static_cast<float>(rows);
    // Some empty bars stay in view behind the end, so that there is always room to go on.
    const int end = song.end(count), wanted = std::max(16, end + 4);
    state.songBarW = state.songZoom > 0.f ? state.songZoom : std::clamp((viewW / s.px - kMargin) / static_cast<float>(wanted), kLeastBar, kMostBar);
    const float bar = state.songBarW * s.px, margin = kMargin * s.px;  // in front of bar 1, room for half of the marker
    const int bars = std::min(kSongBars, std::max(wanted, static_cast<int>((viewW - margin) / bar)));

    for (int v = 0; v < rows; ++v) {
        ImGui::PushID(v);
        ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + kRulerH * s.px + lane * static_cast<float>(v)));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool mix = v == count, selected = !mix && tracks.selectedIndex() == v;
        const float keyW = state.songFaders ? 1.5f * s.px : 0.f, width = nameW - 0.4f * s.px - keyW;
        if (ImGui::InvisibleButton("name", ImVec2(width, laneH)) && !mix) tracks.setSelected(v);
        hint(mix ? "The master fader." : "Show track " + std::to_string(v + 1) + " above.");
        explain(s, mix ? "master" : "select");
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (!mix) {
            const float numberW = (v < 9 ? 1.05f : 1.6f) * s.px;
            dl->AddRectFilled(p, ImVec2(p.x + 0.3f * s.px, p.y + laneH), packColor(trackColor(s, engine, v)), 0.1f * s.px);
            textAt(s.bold, ImVec2(p.x + 0.55f * s.px, p.y + (laneH - s.bold->FontSize) * 0.5f), 2.f * s.px, 0.f, packColor(selected ? s.theme.accent : s.theme.text), std::to_string(v + 1));
            textAt(s.small, ImVec2(p.x + 0.55f * s.px + numberW, p.y + (laneH - s.small->FontSize) * 0.5f), width - 0.7f * s.px - numberW, 0.f, packColor(s.theme.text), presets.shownName(engine, v));
        } else {
            textAt(s.small, ImVec2(p.x + 0.55f * s.px, p.y + (laneH - s.small->FontSize) * 0.5f), width - 0.7f * s.px, 0.f, packColor(s.theme.text), "Full mix");
        }
        if (state.songFaders) {
            ImGui::SetCursorScreenPos(ImVec2(p.x + width, p.y));
            keyButton(s, engine, mix ? kMasterFader : v, ImVec2(keyW, laneH));
        }
        ImGui::PopID();
    }

    ImGui::SetCursorScreenPos(ImVec2(o.x + nameW, o.y));
    const float contentW = margin + bar * static_cast<float>(bars);
    ImGui::SetNextWindowContentSize(ImVec2(contentW, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    const float scrollbar = contentW > viewW + 1.f ? ImGui::GetStyle().ScrollbarSize : 0.f;
    // The wheel moves the page, as everywhere.
    ImGui::BeginChild("timeline", ImVec2(viewW, gridH + scrollbar), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    const ImVec2 inside = ImGui::GetCursorScreenPos();
    const Timeline t{ImVec2(inside.x + margin, inside.y + kRulerH * s.px), bar, lane, laneH};
    ruler(s, state, engine, t, bars);
    markerKeys(state, engine);
    for (int v = 0; v < rows && state.songFaders; ++v) {
        ImGui::PushID(v);
        laneGrid(s, t, v, bars);
        if (v < count)
            for (const SongBlock& b : song.lane(v).blocks()) drawBlock(s, tracks.track(v), b, t, v, false, 0.3f);
        drawFaderLane(s, state, engine, v < count ? v : kMasterFader, {t.at(v, 0), bar, laneH, bars});
        ImGui::PopID();
    }
    for (int v = 0; v < count && !state.songFaders; ++v) {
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
    if (!state.songFaders) {
        followDrag(s, state, engine, t);
        followFade(state, engine, t);
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float bottom = t.origin.y + lane * static_cast<float>(rows);
    if (!song.on()) dl->AddRectFilled(t.origin, ImVec2(t.origin.x + bar * static_cast<float>(bars), bottom), packColor(s.theme.background, 0.35f));
    if (end > 0) {
        const float x = t.at(0, end).x;
        dl->AddLine(ImVec2(x, t.origin.y - 0.5f * s.px), ImVec2(x, bottom), packColor(s.theme.muted), std::max(1.f, 0.1f * s.px));
    }
    drawMarker(s, state, engine, t, bottom);
    // Turn the page when the marker leaves it by itself.
    const double place = engine.songPlace();
    const bool went = place != std::exchange(state.markerSeen, place);
    const float x = margin + bar * static_cast<float>(place / 4.0), seen = x - ImGui::GetScrollX();
    if (went && scrollbar > 0.f && !ImGui::IsMouseDown(0) && (seen < 0.f || seen > viewW)) ImGui::SetScrollX(std::max(0.f, x - 0.1f * viewW));
    const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
    ImGui::EndChild();
    explain(s, "song", top, ImVec2(o.x + all, o.y + gridH + scrollbar));
    if (state.songBlock && hovered && !ImGui::GetIO().WantTextInput && (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false))) {
        song.lane(state.songBlock->first).set(without(song.lane(state.songBlock->first).blocks(), state.songBlock->second));
        state.songBlock.reset();
    }
    if (state.faderKey && state.songFaders && hovered && !ImGui::GetIO().WantTextInput && (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false))) {
        FaderCurve& curve = song.fader(state.faderKey->first);
        curve.set(withoutKey(curve.keys(), state.faderKey->second));
        state.faderKey.reset();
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
