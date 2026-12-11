// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "imgui.h"

namespace synth::ui {

void plotWave(const char* id, const float* y, int n, ImVec2 size);
void plotAdsr(float attack, float decay, float sustain, float release, ImVec2 size);
void plotScope(const float* y, int n, ImVec2 size);
void plotSpectrum(const float* y, int n, ImVec2 size);
void levelMeter(float peakDb, ImVec2 size);
void plotLfo(const char* id, int wave, ImVec2 size);
void plotFilter(const char* id, int type, float cutoffHz, float res, bool on, ImVec2 size);
void plotCurve(const char* id, const float* y, int n, ImVec2 size, float ymin, float ymax);
void plotBars(const char* id, const float* y, int n, ImVec2 size, float ymax);

}  // namespace synth::ui
