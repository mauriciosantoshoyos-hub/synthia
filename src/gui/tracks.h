// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gui/app.h"
#include "gui/widgets.h"

namespace synth::ui {

/// @brief One track per voice: its preset, recording, loop, mute and solo, and a button to add a voice.
void drawTracks(const Style& s, PanelState& state, AudioEngine& engine, PresetStore& presets);

/// @brief Add a voice and select it, ready to pick its preset.
void addVoice(AudioEngine& engine);
/// @brief Take a voice away. The others keep their sounds, and adding a voice brings it back.
void removeVoice(PanelState& state, AudioEngine& engine, PresetStore& presets, int voice);

/// @brief The faders of all voices and the master level.
/// @param tall Draw upright faders with pan, mute and solo, if the width allows it. Else a slim row of sliders.
void drawMixer(const Style& s, PanelState& state, AudioEngine& engine, const PresetStore& presets, bool tall);

}  // namespace synth::ui
