// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gui/app.h"
#include "gui/widgets.h"

#include <string>

namespace synth::ui {

/// @brief The full mix as waveforms, and which frequencies it covers, compared with finished songs.
void drawVisualizer(const Style& s, PanelState& state, AudioEngine& engine, const PresetStore& presets);

/// @brief What to write beside the section's title.
std::string visualizerNote(const PanelState& state);

}  // namespace synth::ui
