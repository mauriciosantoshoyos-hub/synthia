// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gui/app.h"
#include "gui/widgets.h"
#include "voice/voice.h"

namespace synth::ui {

/// @brief The arpeggiator and sequencer.
/// @param number Which voice it is, from 0.
void drawNotes(const Style& s, PanelState& state, AudioEngine& engine, Voice& voice, int number);
/// @brief The signal flow, from the oscillator to the voice's output.
void drawSound(const Style& s, PanelState& state, AudioEngine& engine, Voice& voice);
/// @brief One card with every control for each effect.
void drawEffects(const Style& s, PanelState& state, AudioEngine& engine, Voice& voice);

}  // namespace synth::ui
