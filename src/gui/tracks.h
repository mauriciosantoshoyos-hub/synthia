// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gui/app.h"
#include "gui/widgets.h"

namespace synth::ui {

/// @brief Return a track's color as it is drawn: moved a little if it would be hard to see on this theme.
ImVec4 trackColor(const Style& s, AudioEngine& engine, int track);

/// @brief One track per track: its preset, recording, loop, mute and solo, and a button to add a track.
void drawTracks(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets);

/// @brief Add a track and select it, ready to pick its preset.
void addTrack(PanelState& state, AudioEngine& engine, PresetStore& presets, bool mic);
/// @brief Take a track away. The others keep their sounds, and adding a track brings it back.
void removeTrack(PanelState& state, AudioEngine& engine, PresetStore& presets, int track);

/// @brief The faders of all tracks and the master level.
/// @param tall Draw upright faders with pan, mute and solo, if the width allows it. Else a slim row of sliders.
void drawMixer(const Style& s, PanelState& state, AudioEngine& engine, const PresetStore& presets, bool tall);

}  // namespace synth::ui
