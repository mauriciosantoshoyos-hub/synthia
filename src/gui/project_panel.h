// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gui/app.h"
#include "gui/widgets.h"

namespace synth::ui {

/// @brief The buttons to save and open projects, with their menus.
void drawProjects(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets, Controllers& controllers);
/// @brief How far the writing of sound files is, with a way to stop it. Draws nothing while there is nothing to tell.
void drawExportProgress(const Style& s, PanelState& state);
/// @brief Watch over the writing of sound files, and open what was dropped on the window. Once per frame.
void followExports(PanelState& state, AudioEngine& engine, PresetStore& presets, Controllers& controllers);

/// @brief Save one track into a folder of its own.
void exportTrack(PanelState& state, AudioEngine& engine, const PresetStore& presets, int track);
/// @brief The button that adds an exported track, with its menu.
void drawTrackImport(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets);

/// @brief Bring back the tracks from before they were replaced, along with the settings that a project changed.
void bringTracksBack(PanelState& state, AudioEngine& engine, PresetStore& presets);

}  // namespace synth::ui
