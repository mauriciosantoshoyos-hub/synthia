// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <span>
#include <vector>

namespace synth {

/// @brief A box in pixels, relative to the section it belongs to.
struct Box {
    float x = 0, y = 0, w = 0, h = 0;
    float right() const { return x + w; }
    float bottom() const { return y + h; }
};

/// Sizes of the panel's parts, in ems: multiples of the text height. Everything scales with the font.
namespace em {
constexpr float kPad = 0.75f;       // inside a card
constexpr float kGap = 0.5f;        // between the rows of a card
constexpr float kCardGap = 0.75f;   // between cards
constexpr float kRow = 1.7f;        // a title, or a row of buttons
constexpr float kKnobW = 4.5f;      // one knob with its value and name
constexpr float kKnobH = 5.3f;
constexpr float kGraphMin = 2.6f;
}  // namespace em

/// @brief Return a card's height in ems.
/// @param buttonRows Rows of buttons or fields under the title.
/// @param graph      Height of its graph, or 0.
/// @param knobRows   Rows of knobs.
constexpr float cardHeight(int buttonRows, float graph, int knobRows) {
    return 2 * em::kPad + em::kRow + static_cast<float>(buttonRows) * (em::kGap + em::kRow) +
           (graph > 0 ? em::kGap + graph : 0) + static_cast<float>(knobRows) * (em::kGap + em::kKnobH);
}

/// @brief Return how many rows `knobs` knobs need in a card `cardWidth` ems wide.
int knobRows(int knobs, float cardWidth);

struct Cell {
    float minWidth;  // in ems
    float height;    // in ems, at the minimum width
};

/// @brief Place cards left to right, starting a new row when one is full, and stretch each row to fit.
/// @param width Space available, in pixels.
/// @param px    Pixels per em.
/// @return One box per cell. Cards in a row share the tallest height.
std::vector<Box> flowCards(std::span<const Cell> cells, float width, float px);

/// Total height of a set of boxes.
float bottomOf(std::span<const Box> boxes);

/// @brief Where the signal-flow cards go.
struct SoundLayout {
    /// True when there is room to draw it as a diagram with arrows. Otherwise the cards wrap.
    bool diagram = false;
    Box noise, oscillator, mixer, amp, chain, output, lfo1, lfo2, envelope;
    Box filterFrame;  // around the three filters
    std::array<Box, 3> filters;
    float height = 0;

    std::vector<Box> cards() const {
        return {noise, oscillator, mixer, amp, chain, output, lfo1, lfo2, envelope, filters[0], filters[1], filters[2]};
    }
};
SoundLayout soundLayout(float width, float px);
/// @brief The same for a mic track: a microphone and a take in place of what makes notes. `noise` is the
/// microphone's card and `oscillator` the take's. The mixer, LFO 1 and the envelope have no place in it.
SoundLayout micLayout(float width, float px);

/// @brief Where the arpeggiator and sequencer go, and how many steps fit side by side.
struct NotesLayout {
    Box arpeggiator, sequencer;
    int stepColumns = 16;
    float height = 0;
};
/// @brief Return the height of one step, in ems. Chords have a row for each note, and lower ones.
constexpr float stepHeight(int rows) { return rows > 1 ? 1.65f : 2.25f; }
/// Space between two steps, and between two lines of a long pattern of chords, in ems.
constexpr float kStepGap = 0.25f, kStepLineGap = 0.6f;
/// @brief Return the height of the step grid in ems.
/// @param lines How many times the pattern wraps. Each line has all rows.
constexpr float stepGridHeight(int lines, int rows) {
    return static_cast<float>(lines * rows) * (stepHeight(rows) + kStepGap) - kStepGap +
           (rows > 1 ? static_cast<float>(lines - 1) * kStepLineGap : 0.f);
}
/// @param steps Length of the pattern, 1-32.
/// @param rows  Rows of notes that are shown, 1-8.
NotesLayout notesLayout(float width, float px, int steps, int rows);

}  // namespace synth
