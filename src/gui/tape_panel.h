// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gui/app.h"
#include "gui/widgets.h"

namespace synth::ui {

/// @brief Tell the recorder how everything is to be saved, and show what it has to say. Once per frame.
void followRecorder(PanelState& state, AudioEngine& engine, const PresetStore& presets);

/// @brief The button next to a track's Rec, with what Rec records into, quality and folder.
void drawRecordInto(const Style& s, PanelState& state, AudioEngine& engine, int track, float width);

/// Height of the tall form, in ems.
constexpr float kTapeH = 8.45f;
/// @brief Record the full mix and play it back. The engine must have a recorder.
/// @param tall Three rows, for a place beside the mixer. Else one row that wraps.
void drawTape(const Style& s, PanelState& state, AudioEngine& engine, float width, bool tall);

/// @brief Choose between 16, 24 and 32 bits for sound files.
void qualityButtons(const Style& s, int& bits);

}  // namespace synth::ui
