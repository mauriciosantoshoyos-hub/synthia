// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/fader_lanes.h"

#include "core/param_text.h"
#include "gui/tracks.h"

#include <algorithm>
#include <cmath>

namespace synth::ui {
namespace {

/// Where a level is drawn, from 0 at the bottom to 1. The loud end gets more room, because that is where mixes are made.
float heightOf(float db) {
    const float t = clampf((db - kSilentDb) / (kMaxMixDb - kSilentDb), 0.f, 1.f);
    return t * t;
}
float levelOf(float height) { return std::round(10.f * lerp(kSilentDb, kMaxMixDb, std::sqrt(clampf(height, 0.f, 1.f)))) / 10.f; }

void diamond(ImDrawList* dl, ImVec2 c, float r, ImU32 fill, ImU32 edge, float line) {
    const ImVec2 a(c.x, c.y - r), b(c.x + r, c.y), d(c.x, c.y + r), e(c.x - r, c.y);
    dl->AddQuadFilled(a, b, d, e, fill);
    dl->AddQuad(a, b, d, e, edge, line);
}

std::string faderName(int which) { return which == kMasterFader ? "the full mix" : "track " + std::to_string(which + 1); }

}  // namespace

int timeStep(float bar) { return bar >= 160.f ? 1 : bar >= 40.f ? 4 : kSixteenths; }

std::string placeText(int at) {
    const int beat = at % kSixteenths / 4 + 1, part = at % 4;
    return "bar " + std::to_string(at / kSixteenths + 1) + (at % kSixteenths ? ", beat " + std::to_string(beat) + (part ? "." + std::to_string(part + 1) : "") : "");
}

void drawFaderLane(const Style& s, PanelState& state, AudioEngine& engine, int which, const LaneView& view) {
    FaderCurve& curve = engine.song().fader(which);
    const FaderKeys keys = curve.keys();
    const ImVec2 a = view.origin, b(a.x + view.bar * static_cast<float>(view.bars), a.y + view.height);
    const float pad = 0.35f * s.px, step = view.bar / kSixteenths;
    const auto xOf = [&](double at) { return a.x + step * static_cast<float>(at); };
    const auto yOf = [&](float db) { return b.y - pad - (view.height - 2 * pad) * heightOf(db); };
    const auto dbAt = [&](float y) { return levelOf((b.y - pad - y) / (view.height - 2 * pad)); };

    ImGui::SetCursorScreenPos(a);
    ImGui::InvisibleButton("fader lane", ImVec2(b.x - a.x, view.height));
    const ImVec2 mouse = ImGui::GetMousePos();
    const bool hot = ImGui::IsItemHovered();
    const float reach = 0.65f * s.px;
    const auto near = [&](ImVec2 p) {
        const FaderKey* found = nullptr;
        float least = reach * reach;
        for (const FaderKey& k : keys) {
            const float dx = xOf(k.at) - p.x, dy = yOf(k.db) - p.y;
            if (dx * dx + dy * dy < least) {
                least = dx * dx + dy * dy;
                found = &k;
            }
        }
        return found;
    };
    const int grid = timeStep(view.bar);
    const auto placeAt = [&](float x) { return std::clamp(static_cast<int>(std::lround((x - a.x) / (step * static_cast<float>(grid)))) * grid, 0, kLastFaderPlace); };

    if (ImGui::IsItemActivated()) {
        const FaderKey* k = near(ImGui::GetIO().MouseClickedPos[0]);
        const int at = k ? k->at : placeAt(ImGui::GetIO().MouseClickedPos[0].x);
        // While a keyframe is dragged, those that it passes stay. Only the one where it is dropped gives way.
        state.keyDrag = PanelState::KeyDrag{which, withoutKey(keys, at), k != nullptr, at};
        if (!k) curve.set(withKey(keys, {at, dbAt(ImGui::GetIO().MouseClickedPos[0].y)}));
        state.faderKey = {which, at};
        state.songBlock.reset();
        if (which != kMasterFader) engine.tracks().setSelected(which);
        engine.song().setOn(true);
    }
    if (state.keyDrag && state.keyDrag->fader == which) {
        PanelState::KeyDrag& d = *state.keyDrag;
        if (ImGui::IsMouseDragging(0, 2.f)) d.still = false;
        if (!d.still && curve.keys().size() <= kMostFaderKeys) {
            d.at = placeAt(mouse.x);
            curve.set(withKey(d.rest, {d.at, dbAt(mouse.y)}));
            state.faderKey = {which, d.at};
        }
        if (!ImGui::IsMouseDown(0)) state.keyDrag.reset();
    }
    const bool dragged = state.keyDrag && state.keyDrag->fader == which;
    const FaderKey* under = hot && !dragged ? near(mouse) : nullptr;
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && under) {
        curve.set(withoutKey(keys, under->at));
        state.faderKey.reset();
        under = nullptr;
    }

    const FaderKeys shown = curve.keys();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 ink = packColor(which == kMasterFader ? s.theme.text : trackColor(s, engine, which));
    const float line = std::max(1.5f, 0.12f * s.px), zero = yOf(0.f);
    dl->AddLine(ImVec2(a.x, zero), ImVec2(b.x, zero), packColor(s.theme.muted, 0.35f), std::max(1.f, 0.06f * s.px));
    if (shown.empty()) {
        const float y = yOf(engine.tracks().mixer().faderDb(which));
        for (float x = a.x; x < b.x; x += s.px) dl->AddLine(ImVec2(x, y), ImVec2(std::min(b.x, x + 0.5f * s.px), y), packColor(s.theme.muted, 0.8f), line);
    } else {
        // A straight line in decibels isn't one here, so it is drawn in short pieces.
        const float clipA = std::max(a.x, dl->GetClipRectMin().x - 10.f), clipB = std::min(b.x, dl->GetClipRectMax().x + 10.f);
        const auto at = [&](float x) { return ImVec2(x, yOf(*levelAt(shown, static_cast<double>((x - a.x) / step) / 4.0))); };
        for (float x = clipA; x < clipB;) {
            float next = std::min(clipB, x + 5.f);
            for (const FaderKey& k : shown)
                if (const float kx = xOf(k.at); kx > x + 0.01f && kx < next) next = kx;  // corners stay sharp
            dl->AddLine(at(x), at(next), ink, line);
            x = next;
        }
        for (const FaderKey& k : shown) {
            const ImVec2 c(xOf(k.at), yOf(k.db));
            if (c.x < clipA || c.x > clipB) continue;
            const bool chosen = state.faderKey && state.faderKey->first == which && state.faderKey->second == k.at;
            diamond(dl, c, (chosen || (under && under->at == k.at) ? 0.48f : 0.36f) * s.px, chosen ? packColor(s.theme.accent) : ink, packColor(s.theme.graph), std::max(1.f, 0.1f * s.px));
        }
    }
    explain(s, "song.faders.lane");
    if (dragged) {
        const float db = levelAt(shown, state.keyDrag->at / 4.0).value_or(0.f);
        ImGui::SetTooltip("%s", (decibelText(db) + " at " + placeText(state.keyDrag->at)).c_str());
    } else if (under) {
        hint("The fader of " + faderName(which) + " stands at " + decibelText(under->db) + " here, at " + placeText(under->at) + ".\n\nDrag: move it\nRight-click or Del: delete it");
    } else if (hot) {
        hint("Click: a keyframe for the fader of " + faderName(which) + ", " + decibelText(dbAt(mouse.y)) + " at " + placeText(placeAt(mouse.x)) +
             (shown.empty() ? ".\n\nWith one keyframe, the fader always stands there. With two, it moves from one to the other." : "."));
    }
}

void keyButton(const Style& s, AudioEngine& engine, int which, ImVec2 size) {
    Song& song = engine.song();
    FaderCurve& curve = song.fader(which);
    const FaderKeys keys = curve.keys();
    const int at = faderPlace(engine.songPlace());
    const bool here = hasKey(keys, at);
    ImGui::PushID(which);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("key", size)) {
        curve.set(here ? withoutKey(keys, at) : withKey(keys, {at, engine.tracks().mixer().faderDb(which)}));
        song.setOn(true);
    }
    const bool hot = ImGui::IsItemHovered();
    // Empty: no keyframes. Outlined: it has some. Filled: there is one right here.
    const ImU32 edge = packColor(hot ? s.theme.text : keys.empty() ? s.theme.muted : s.theme.accent);
    diamond(ImGui::GetWindowDrawList(), ImVec2(p.x + 0.5f * size.x, p.y + 0.5f * size.y), 0.38f * s.px, here ? packColor(s.theme.accent) : packColor(s.theme.graph, 0.f), edge, std::max(1.2f, 0.1f * s.px));
    hint(here ? "There is a keyframe for this fader at " + placeText(at) + ". Click to take it away."
              : "Keyframe: remember where this fader stands at " + placeText(at) + ", where the marker is." +
                    (keys.empty() ? " Put the marker somewhere else, move the fader and click again, and the fader moves by itself in between." : ""));
    explain(s, "mixer.key");
    ImGui::PopID();
}

void followFaderMoves(PanelState& state, AudioEngine& engine) {
    Song& song = engine.song();
    FinalMixer& mix = engine.tracks().mixer();
    // Tracks that come, go or move up bring their levels along. Those aren't moves.
    const bool others = std::exchange(state.faderTracks, engine.tracks().trackCount()) != engine.tracks().trackCount();
    const bool records = song.on() && song.recordsFaders() && !others;
    const bool playing = engine.playingSong();
    for (int i = 0; i <= kMasterFader; ++i) {
        const std::size_t k = static_cast<std::size_t>(i);
        FaderCurve& curve = song.fader(i);
        FaderKeys& moved = state.faderMoves[k];
        const float now = mix.faderDb(i);
        if (records && playing && engine.faderHeld(i)) {
            const int at = faderPlace(engine.songPlace());
            // The song may have started over, or gone somewhere else.
            if (!moved.empty() && at < moved.back().at) {
                curve.set(withMove(curve.keys(), moved, state.faderRest[k]));
                moved.clear();
            }
            if (!moved.empty() && moved.back().at == at) moved.back().db = now;
            else moved.push_back({at, now});
            continue;
        }
        if (!moved.empty()) {
            curve.set(withMove(curve.keys(), moved, state.faderRest[k]));
            moved.clear();
        } else if (records && !playing && engine.fadersFollow() == song.start()) {
            // While the song stands still, moving a fader makes its keyframe at the marker.
            const float stood = levelAt(curve.keys(), song.start()).value_or(state.faderRest[k]);
            if (std::fabs(now - stood) > 0.06f) curve.set(withKey(curve.keys(), {faderPlace(song.start()), now}));
        }
        state.faderRest[k] = now;
    }
}

}  // namespace synth::ui
