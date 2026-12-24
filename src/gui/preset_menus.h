// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gui/app.h"
#include "gui/widgets.h"

#include <string>

namespace synth::ui {

/// @brief Show a message in the top bar for a while.
void say(PanelState& state, std::string text, double seconds = 5.0);

/// @brief A line of a list, with its text in the middle and a note at the right end. A click doesn't close the menu.
bool listRow(const Style& s, const std::string& name, bool selected, const std::string& note);

/// @brief Go to the next or previous preset of a voice.
/// @param direction 1 or -1.
void stepPreset(PanelState& state, AudioEngine& engine, PresetStore& presets, int voice, int direction);

/// @brief The preset of one voice, with everything that can be done to it. It touches no other voice.
/// @param menuWidth Width of the list of presets while it is closed, in pixels.
void drawVoicePreset(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets, int voice, float menuWidth);
/// @brief Load and save setups. They replace all voices at once, so they live apart from the presets and say so.
void drawSetups(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets);

}  // namespace synth::ui
