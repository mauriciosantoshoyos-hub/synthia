// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gui/app.h"
#include "gui/widgets.h"

namespace synth::ui {

/// @brief The bar that is shown in mapping mode: what to do next, and each controller with its map.
///
/// It also assigns: the control chosen on the panel gets the next button, pad or fader that is used.
void drawMappingBar(const Style& s, PanelState& state, AudioEngine& engine, Controllers& controllers, const HostInfo& host);

/// @brief Do what controllers asked for that only the panel can do, such as going to the next preset.
void followControllers(PanelState& state, AudioEngine& engine, PresetStore& presets, Controllers& controllers);

}  // namespace synth::ui
