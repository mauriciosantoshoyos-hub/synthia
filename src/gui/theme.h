// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "imgui.h"

namespace synth::theme {

struct Colors {
    ImVec4 bg{0.07f, 0.08f, 0.10f, 1.f};
    ImVec4 panel{0.10f, 0.12f, 0.14f, 1.f};
    ImVec4 osc{0.42f, 0.28f, 0.12f, 1.f};
    ImVec4 env{0.12f, 0.32f, 0.20f, 1.f};
    ImVec4 amp{0.40f, 0.28f, 0.08f, 1.f};
    ImVec4 note{0.10f, 0.28f, 0.28f, 1.f};
    ImVec4 filter{0.12f, 0.22f, 0.36f, 1.f};
    ImVec4 fx{0.24f, 0.12f, 0.32f, 1.f};
    ImVec4 accent{0.95f, 0.62f, 0.18f, 1.f};
    ImVec4 text{0.90f, 0.90f, 0.88f, 1.f};
};

const Colors& colors();
void apply();

}  // namespace synth::theme
