// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "imgui.h"

#include <string_view>

namespace synth::ui {

/// @brief The signs on the buttons. They are drawn, not letters of a font, so they are sharp at every size.
enum class Icon {
    None, Save, Folder, Sliders, Metronome, Gear, Pads, Question, Warning, Dots, Export, Import, Piano, Microphone, Loop, Headphones, Pencil, Trash,
    Undo, Redo, Steps, Fit, Refresh, Check, Moon, Sun, Keep, Scissors, Silence, Copy, Paste, Quieter, Louder, Loudest, FadeIn, FadeOut, Reverse,
    Earlier, Later, Magnet, ZoomIn, ZoomOut, NewPage, Close, ToStart, Back, Play, Pause, Stop, Forward, ToEnd, Faders, Rows, Count
};

/// @brief Return the sign that belongs to a button's label, so that a word has the same sign everywhere.
/// @param label As given to button(). What follows ## doesn't count.
Icon iconFor(std::string_view label);

/// @brief Draw a sign.
/// @param center Its middle on the screen.
/// @param size   Its width and height in pixels.
void drawIcon(ImDrawList* dl, Icon icon, ImVec2 center, float size, ImU32 color);

}  // namespace synth::ui
