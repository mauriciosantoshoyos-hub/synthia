// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "imgui.h"

namespace synth::theme {

struct Colors {
    ImVec4 bg{0.055f, 0.06f, 0.07f, 1.f};
    ImVec4 panel{0.09f, 0.10f, 0.12f, 1.f};
    ImVec4 bar{0.08f, 0.085f, 0.10f, 1.f};
    ImVec4 osc{0.145f, 0.10f, 0.055f, 1.f};
    ImVec4 env{0.07f, 0.145f, 0.11f, 1.f};
    ImVec4 amp{0.16f, 0.125f, 0.05f, 1.f};
    ImVec4 note{0.07f, 0.13f, 0.13f, 1.f};
    ImVec4 filter{0.055f, 0.13f, 0.145f, 1.f};
    ImVec4 fx{0.13f, 0.075f, 0.15f, 1.f};
    ImVec4 accent{0.95f, 0.62f, 0.18f, 1.f};
    ImVec4 gold{0.95f, 0.70f, 0.28f, 1.f};
    ImVec4 mod{0.40f, 0.82f, 0.48f, 1.f};
    ImVec4 text{0.90f, 0.90f, 0.88f, 1.f};
    ImVec4 muted{0.55f, 0.56f, 0.54f, 1.f};
    ImVec4 onAccent{0.12f, 0.10f, 0.06f, 1.f};
    ImVec4 button{0.16f, 0.17f, 0.20f, 1.f};
    ImVec4 buttonOff{0.14f, 0.15f, 0.17f, 1.f};
    ImVec4 frame{0.10f, 0.11f, 0.14f, 1.f};
    ImVec4 border{1.f, 1.f, 1.f, 0.08f};
    ImVec4 popup{0.10f, 0.11f, 0.13f, 0.98f};
    ImVec4 plotBg{0.f, 0.f, 0.f, 0.25f};
    ImVec4 error{0.95f, 0.45f, 0.35f, 1.f};
};

const Colors& colors();
bool dark();
int fontSize();
void apply(bool darkTheme, int fontPx);
void apply();

inline ImU32 u32(ImVec4 c, float a = -1.f) {
    if (a >= 0.f) c.w = a;
    return ImGui::ColorConvertFloat4ToU32(c);
}

}  // namespace synth::theme
