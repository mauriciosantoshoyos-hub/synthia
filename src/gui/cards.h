// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gui/app.h"
#include "gui/widgets.h"
#include "track/track.h"

namespace synth::ui {

/// @brief The arpeggiator and sequencer.
/// @param number Which track it is, from 0.
void drawNotes(const Style& s, PanelState& state, AudioEngine& engine, Track& track, int number);
/// @brief The signal flow, from the oscillator to the track's output.
void drawSound(const Style& s, PanelState& state, AudioEngine& engine, Track& track);
/// @brief One card with every control for each effect.
void drawEffects(const Style& s, PanelState& state, AudioEngine& engine, Track& track);

}  // namespace synth::ui
