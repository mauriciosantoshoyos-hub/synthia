// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gui/app.h"
#include "gui/widgets.h"

namespace synth::ui {

/// @brief What a fader lane needs to know about the timeline.
struct LaneView {
    ImVec2 origin;  // upper left corner of the lane, at bar 1
    float bar;      // width of a bar
    float height;
    int bars;       // how many are shown
};

/// @brief Draw the keyframes of a fader with the line between them, and let the mouse make, move and delete them.
/// @param which A track, or kMasterFader.
void drawFaderLane(const Style& s, PanelState& state, AudioEngine& engine, int which, const LaneView& view);

/// @brief A diamond that makes a keyframe at the marker, or takes the one that is there away.
void keyButton(const Style& s, AudioEngine& engine, int which, ImVec2 size);

/// @brief Make keyframes out of moves of the faders, while that is switched on. Once per frame.
void followFaderMoves(PanelState& state, AudioEngine& engine);

/// @brief Return the finest step that can be hit with the mouse, in sixteenths: a bar, a beat or a sixteenth.
/// @param bar Width of a bar in pixels.
int timeStep(float bar);

/// @brief Say where something is, such as "bar 5, beat 3".
std::string placeText(int sixteenths);

}  // namespace synth::ui
