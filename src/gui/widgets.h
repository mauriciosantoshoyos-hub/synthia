// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "control/controllers.h"
#include "core/params.h"
#include "gui/layout.h"
#include "gui/theme.h"
#include "imgui.h"

#include <functional>
#include <span>
#include <string>
#include <vector>

namespace synth::ui {

/// @brief What a click means while the panel is in mapping mode: "this one", instead of using the control.
struct Mapping {
    const Controllers& controllers;
    int selectedTrack = 0;
    std::string chosen;           // the target that waits for a button, pad or fader
    bool followSelection = false; // a track's controls stand for the selected track, not for the one shown
    std::string clicked;          // set by mappable()
};

/// @brief What the mouse is on while the panel is in help mode. The smallest thing under it counts.
struct Help {
    const ControlTargets& targets;
    std::string chosen;                   // what is explained now
    std::string reveal;                   // what should be scrolled to
    std::string hovered{};                // set by explain(), as is the rest
    float area = 3e38f;
    ImVec2 from{}, to{}, clipFrom{}, clipTo{};
};

/// @brief What every widget needs to draw itself. Made once per frame and passed down.
struct Style {
    const Theme& theme;
    float px;  // pixels per em
    ImFont* bold;
    ImFont* small;
    Mapping* mapping = nullptr;  // only in mapping mode
    Help* help = nullptr;        // only in help mode

    ImVec2 size(float w, float h) const { return ImVec2(w * px, h * px); }
};

/// @brief Show an explanation when the mouse rests on the last widget, even a disabled one.
void hint(const std::string& text);

/// @brief Let the last widget be assigned to a controller. Does nothing outside mapping mode.
///
/// In mapping mode, widgets are disabled. This outlines them, names what they are assigned to, and catches clicks.
/// @param target See ControlTargets.
void mappable(const Style& s, const std::string& target);
void mappable(const Style& s, const std::string& target, ImVec2 min, ImVec2 max);
void mappable(const Style& s, const ParamOwner& owner, int index);

/// @brief Let the help explain the last widget, or a part of the panel. Does nothing outside help mode.
///
/// Everything that is mappable() can be explained already.
/// @param topic See findHelp().
void explain(const Style& s, const std::string& topic);
void explain(const Style& s, const std::string& topic, ImVec2 min, ImVec2 max);
/// @brief Let the help explain the card, or other child window, that is being drawn.
void explainWindow(const Style& s, const std::string& topic);

/// @brief Draw text at a screen position, cut with "…" when it is wider than `maxWidth`.
/// @param align 0 left, 0.5 centered, 1 right.
void textAt(ImFont* font, ImVec2 pos, float maxWidth, float align, ImU32 color, const std::string& text);

/// @brief Continue the current row if the next item fits, else start a new one.
/// @param nextWidth Width of the next item, in pixels.
/// @param gap       Space before it, in pixels; negative uses the normal spacing.
void flow(float nextWidth, float gap = -1.f);
/// Width of a button with this label, together with its sign if it has one.
float buttonWidth(const char* label);
/// Width of a button that shows only a sign.
float signWidth();

/// @brief A push button. If iconFor() knows a sign for the label, it stands in front of it. Where there is no room for
/// both, the sign stands alone.
/// @param active Draws it in the accent color, for a choice that is selected.
bool button(const Style& s, const char* label, bool active = false, ImVec2 size = ImVec2(0, 0));

/// @brief A push button that lights up in a color of its own while it is on.
bool litButton(const Style& s, const char* label, bool on, ImVec4 color, ImVec4 ink, ImVec2 size = ImVec2(0, 0));

/// @brief A push button that shows only the sign of its label. It needs a hint() that says what it does.
bool signButton(const Style& s, const char* label, bool active = false);
/// @brief A tall button with the sign of its label above the small text, for a row of tools.
bool toolButton(const Style& s, const char* label, bool active = false);
float toolWidth(const Style& s, const char* label);

/// @brief An on/off pill. Returns true when clicked.
bool toggle(const Style& s, const char* id, bool on);
/// @brief An on/off pill for a parameter.
void toggle(const Style& s, ParamOwner& owner, int index);

/// @brief One button per choice of a parameter. Wraps when the row is full.
void choices(const Style& s, ParamOwner& owner, int index);
/// @brief A drop-down with a parameter's choices.
/// @param label In front of it. May be empty when the choices speak for themselves.
/// @param width In ems.
void choiceMenu(const Style& s, const char* label, ParamOwner& owner, int index, float width);

/// @brief A drop-down list. Returns the newly picked index, or -1.
int pick(const char* id, std::span<const std::string> items, int current, float widthPx);

/// Any value a knob can turn. Lets the mixer and steps use the same knob as the modules.
struct Value {
    const ParamInfo& info;
    float value;
    std::function<void(float)> set;
    std::string target{};               // what a controller calls it, if anything
    const ParamOwner* owner = nullptr;  // or the parameter that it is
    int index = 0;
};
Value valueOf(ParamOwner& owner, int index);

/// @brief A rotary knob with its value and name underneath, `em::kKnobW` ems wide.
///
/// Drag up or right to turn it, with Shift for fine steps. Double-click resets. Right-click types a value.
/// @param text Replaces the value shown, for example with a synced time. Empty shows the value itself.
void knob(const Style& s, const Value& v, const std::string& text = {});
void knob(const Style& s, ParamOwner& owner, int index);
/// @brief A row of knobs that wraps to the width of the card.
void knobs(const Style& s, ParamOwner& owner, std::initializer_list<int> indexes);
/// @brief A small knob that fits in a row of text.
void miniKnob(const Style& s, const Value& v);
/// @brief A horizontal slider with its value written on it.
/// @param meter Fills the track behind the handle, 0..1, or negative for none.
void slider(const Style& s, const Value& v, float width, const std::string& text, float meter = -1.f);
/// @brief An upright fader with a meter next to it.
/// @param meter 0..1.
void fader(const Style& s, const Value& v, ImVec2 size, const std::string& text, float meter);

/// @brief Start a card at `box`, relative to `origin` on the screen. End it with endCard().
/// @param on     Draws the title dimmed when false.
/// @param copies How many of this part there are, one for each note that the track can play. See badge().
void beginCard(const Style& s, const char* id, ImVec2 origin, const Box& box, CardKind kind, const char* title,
               bool on = true, int copies = 1);
/// @brief Write "×5" next to the title of a part that exists once per note. Nothing for 1.
/// @param at Upper left corner on the screen.
void badge(const Style& s, ImVec2 at, int copies, ImVec4 color);
float badgeWidth(const Style& s, int copies);

/// @brief A field for longer texts, such as folders. Returns whether it changed.
/// @param empty Shown while there is no text.
/// @param most  How many bytes the text can have.
bool textField(const char* id, const char* empty, std::string& text, float width, std::size_t most = 1023);
void endCard();
/// @brief Put the next widget on the title row, at the right edge.
void titleRight(float widthPx);

/// Height left in the card after reserving `rows` rows of `rowHeight` ems below.
float remainingHeight(const Style& s, int rows, float rowHeight);

struct Curve {
    std::span<const float> y;
    float low, high;       // values at the bottom and top edge
    ImVec4 color;
    float fillFrom = 2e9f;  // shade between the curve and this value; huge means no shading
};
/// @brief Draw a graph's frame and return where its inside is on the screen. Takes up layout space.
Box graphFrame(const Style& s, ImVec2 size, std::span<const float> verticalLines = {}, float horizontal = 0.5f);
void drawCurve(const Style& s, const Box& area, const Curve& c);
void drawBars(const Style& s, const Box& area, std::span<const float> heights, ImVec4 color);
/// @brief A dot on a graph that can be dragged. Returns true, with the new 0..1 position, while it moves.
bool dragHandle(const Style& s, const char* id, const Box& area, ImVec2* position, const char* label, bool active);

/// @brief Draw a right-angled arrow through `points` on the screen.
void arrow(const Style& s, std::span<const ImVec2> points, bool dashed);

}  // namespace synth::ui
