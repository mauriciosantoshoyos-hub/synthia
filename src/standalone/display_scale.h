// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace synth {

/// @brief Return how much larger than normal this display's text should be: 1 at 96 DPI, 2 at 192.
///
/// Uses $SYNTH_SCALE if it is set, else the desktop's Xft.dpi setting, which other X11 programs follow too.
/// On Windows it is the scale in the display settings.
float displayScale();

}  // namespace synth
