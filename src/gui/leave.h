// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gui/app.h"
#include "gui/widgets.h"

namespace synth::ui {

/// @brief Start a new project or close Synthia. Asks first if something would be lost.
void askToLeave(PanelState& state, AudioEngine& engine, PresetStore& presets, Leave what);
/// @brief Go on with what the user wanted to do after saving. Call it when a project was saved.
void projectSaved(PanelState& state, AudioEngine& engine, PresetStore& presets);
/// @brief Notice when the window is to be closed, and close Synthia once all files are written. Once per frame.
void followLeaving(PanelState& state, AudioEngine& engine, PresetStore& presets);

/// @brief The button for a new project.
void drawNewProject(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets);
/// @brief The button that closes Synthia.
void drawClose(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets);
/// @brief The question whether to save first. Draws nothing while there is nothing to ask.
void drawLeaveQuestion(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets);

}  // namespace synth::ui
