// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gui/app.h"
#include "gui/widgets.h"

namespace synth::ui {

/// @brief Open the editor for the take in one of a mic track's loops.
void editTake(PanelState& state, int track, int slot);
/// @brief Open the editor for the recording of the mix that is chosen.
void editMix(PanelState& state);

/// @brief Draw the editor if it is open, in a window above the panel, and act on what is done in it.
///
/// A take changes at once, so the loop plays every edit. A recording of the mix is played with its edits, and they
/// go into a new file when the user saves them, or chooses something else.
void drawSoundEditor(const Style& s, PanelState& state, AudioEngine& engine);

}  // namespace synth::ui
