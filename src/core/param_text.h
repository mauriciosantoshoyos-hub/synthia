// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/params.h"

#include <optional>
#include <string>

namespace synth {

/// @brief Return a parameter's value the way people read it, such as "2.4 kHz", "250 ms" or "Saw".
std::string paramText(const ParamInfo& p, float value);

/// @brief Return a decibel level, with "−∞ dB" for silence.
std::string decibelText(float db);

/// @brief Read what a person typed for a parameter.
///
/// Understands "2.4k", "250 ms", "1.5 s", "50%", "-inf" and choice names. A bare number means the unit that
/// `current` is shown in: "5" is 5 ms next to "12 ms" and 5 s next to "2.00 s". Where that would be out of
/// range, it means the other unit.
/// @param current The parameter's value now.
/// @return The nearest allowed value, or nothing if the text makes no sense.
std::optional<float> parseParamText(const ParamInfo& p, const std::string& text, float current);

/// @brief Return where `value` sits between a parameter's ends, 0..1, along its curve.
float paramToKnob(const ParamInfo& p, float value);
/// @brief Return the value at knob position `t` (0..1). The inverse of paramToKnob.
float knobToParam(const ParamInfo& p, float t);

/// @brief Return a note's name, with C4 for 60.
std::string noteName(int midiNote);

}  // namespace synth
