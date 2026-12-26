// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gui/app.h"
#include "gui/widgets.h"

namespace synth::ui {

/// Width of the help beside the panel, in pixels.
float helpWidth(float windowWidth, float px);

/// @brief Draw the help: a picture of how everything belongs together, and the text about what was clicked.
/// @param s Without its help mode, because the help's own buttons work.
void drawHelp(const Style& s, PanelState& state, AudioEngine& engine);

/// @brief Outline what the mouse is on, and choose it when it is clicked. Call it when the panel is drawn.
void finishHelp(const Style& s, PanelState& state, const Help& help);

}  // namespace synth::ui
