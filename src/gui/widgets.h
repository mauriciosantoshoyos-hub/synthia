// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/module.h"
#include "fx/effect.h"
#include "imgui.h"

namespace synth::ui {

bool knob(const char* label, float* value, float min, float max, const char* fmt,
          bool logScale = false, float size = 38.f);
bool modeButtons(const char* id, int* current, const char* const* labels, int count);
void moduleCard(const char* title, ImVec4 color, ImVec2 size);
bool toggle(const char* label, bool* on);
bool paramKnob(Module& m, int index, float size = 38.f);
bool paramKnob(Effect& e, int index, float size = 38.f);

bool onOff(const char* id, bool* on);
void beginCard(const char* id, ImVec2 pos, ImVec2 size, ImVec4 bg);
void beginCard(const char* id, ImVec2 size, ImVec4 bg);
void cardTitle(const char* title, bool* on = nullptr);
void endCard();
ImVec2 cardScreen();
ImVec2 cardSize();

void flowArrow(ImDrawList* dl, ImVec2 from, ImVec2 to, ImU32 col, bool dashed = false);

}  // namespace synth::ui
