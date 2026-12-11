// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/module.h"
#include "imgui.h"

namespace synth::ui {

bool knob(const char* label, float* value, float min, float max, const char* fmt,
          bool logScale = false);
bool modeButtons(const char* id, int* current, const char* const* labels, int count);
void moduleCard(const char* title, ImVec4 color, ImVec2 size);
bool toggle(const char* label, bool* on);

// Bind a module param (linear or log as ParamInfo says) as a knob.
bool paramKnob(Module& m, int index);

}  // namespace synth::ui
