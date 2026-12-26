// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// The key for shortcuts and for copying while dragging, as its keyboard calls it. A macro, so that it can stand
/// between two texts. Dear ImGui swaps the keys themselves on a Mac.
#ifdef __APPLE__
#define SYNTH_CTRL "Cmd"
#else
#define SYNTH_CTRL "Ctrl"
#endif
