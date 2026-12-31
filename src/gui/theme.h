// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "imgui.h"

namespace synth {

/// What a card is for. Each kind has its own background tint and title color.
enum class CardKind { Source, Level, Filter, Modulator, Effect, Note, Count };

struct CardColors {
    ImVec4 fill, border, title;
};

/// @brief Every color of the panel. Immutable once made.
struct Theme {
    bool dark;
    ImVec4 background, bar, border;
    ImVec4 text, muted;
    ImVec4 accent, onAccent;     // selected buttons and switches that are on
    ImVec4 control, controlHover;  // buttons and fields at rest
    ImVec4 knobFace, knobTrack;
    ImVec4 graph, graphGrid;     // graph background and its guide lines
    ImVec4 signal, modulation;   // arrows, and the curves of the same meaning
    ImVec4 onModulation;
    ImVec4 danger, onDanger;
    ImVec4 record, onRecord;     // recording, and tracks that are muted
    CardColors cards[static_cast<int>(CardKind::Count)];

    const CardColors& card(CardKind k) const { return cards[static_cast<int>(k)]; }
};

Theme makeTheme(bool dark);

/// @brief Return the WCAG contrast ratio of two opaque colors, 1 to 21. Body text needs 4.5.
float contrastRatio(ImVec4 a, ImVec4 b);

/// @brief Give Dear ImGui's own widgets the theme's colors, and sizes that match the text.
/// @param em Height of the text in pixels. Everything scales with it.
void applyStyle(const Theme& theme, float em);

/// @brief Return a color that stands out from a background, by moving it toward white or black as far as needed.
/// @param least The contrastRatio() that it must have.
ImVec4 standOut(ImVec4 color, ImVec4 background, float least);

ImU32 packColor(ImVec4 c, float alpha = 1.f);

}  // namespace synth
