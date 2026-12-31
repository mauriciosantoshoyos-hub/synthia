// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gui/app.h"
#include "gui/widgets.h"

#include <string>

namespace synth::ui {

/// @brief Tell the engine how late the microphone is, and act on what it measured. Once per frame.
void followMic(PanelState& state, AudioEngine& engine);

/// @brief Which microphone to use, and how late it is.
/// @param column Where the fields begin, in pixels.
/// @param field  How wide they are.
void micSettings(const Style& s, PanelState& state, AudioEngine& engine, float column, float field);

/// @brief A meter that shows how loud the microphone is. Click it for its settings.
void micMeter(const Style& s, PanelState& state, AudioEngine& engine, ImVec2 size);
/// @brief The switch for hearing yourself.
void hearButton(const Style& s, MicPart& mic, const std::string& target, ImVec2 size);

/// @brief Draw a take's waveform.
/// @param from,to Which part of the take goes from the left to the right edge, as shares. What lies behind the end
/// of the take stays empty.
void waveform(const Take& take, ImVec2 a, ImVec2 b, double from, double to, ImU32 ink);
/// @brief Draw a mic track's chosen take where other tracks show their notes.
/// @param color For a take that plays.
void takePicture(const Style& s, AudioEngine& engine, Track& track, ImVec4 color, ImVec2 size);
/// @brief Return a take's length, such as "0:16".
std::string takeTime(const Take& take);

}  // namespace synth::ui
