// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gui/app.h"
#include "gui/widgets.h"

namespace synth::ui {

/// @brief Draw the timeline: a lane for each track, with the blocks that it plays.
void drawSong(const Style& s, PanelState& state, AudioEngine& engine, const PresetStore& presets);

/// @brief One line about the song, for the section's header.
std::string songNote(AudioEngine& engine);

/// @brief While a loop is recorded in the song, put a block with it where the keys were played. Once per frame.
void followSongRecording(PanelState& state, AudioEngine& engine);

/// @brief Choose which of its loops a track shows, records and plays outside the song.
void loopMenu(const Style& s, Looper& loop, float width);

/// Minutes and seconds of a number of bars.
std::string songTime(int bars, float bpm);

}  // namespace synth::ui
