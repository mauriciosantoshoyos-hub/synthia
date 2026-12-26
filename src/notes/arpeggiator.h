// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/params.h"
#include "notes/held_notes.h"
#include "notes/rates.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace synth {

enum class ArpPattern { Up, Down, UpDown, Random, AsPlayed };

/// @brief Pick the held note that the arpeggiator plays at one step.
/// @param set     Held notes, oldest first.
/// @param octaves How many octaves to climb (1-4). Notes above 127 are brought down an octave.
/// @param step    Steps since the arpeggio began, from 0.
/// @param random  Generator state; only the Random pattern uses it.
/// @return The note to play and its velocity, or velocity 0 when nothing is held.
inline HeldNote arpNote(const HeldNotes& set, ArpPattern pattern, int octaves, uint32_t step, uint32_t random) {
    if (set.empty()) return {};
    HeldNotes order = set;
    if (pattern != ArpPattern::AsPlayed) {
        std::sort(order.notes.begin(), order.notes.begin() + order.count,
                  [](const HeldNote& a, const HeldNote& b) { return a.note < b.note; });
    }
    const uint32_t total = static_cast<uint32_t>(order.count * std::clamp(octaves, 1, 4));
    uint32_t i = step % total;
    if (pattern == ArpPattern::Down) {
        i = total - 1 - i;
    } else if (pattern == ArpPattern::UpDown && total > 1) {
        // The top and bottom notes play once per turn, so a full cycle is 2 * total - 2 steps.
        const uint32_t k = step % (2 * total - 2);
        i = k < total ? k : 2 * total - 2 - k;
    } else if (pattern == ArpPattern::Random) {
        i = static_cast<uint32_t>(randomIndex(random, static_cast<int>(total)));
    }
    const uint32_t held = static_cast<uint32_t>(order.count);
    HeldNote out = order.notes[i % held];
    int note = out.note + 12 * static_cast<int>(i / held);
    while (note > 127) note -= 12;
    out.note = static_cast<uint8_t>(note);
    return out;
}

inline constexpr const char* kArpChordNames[] = {"No chord", "Fifth", "Major", "Minor", "7th", "Minor 7th", "Sus 4"};
inline constexpr int kArpChordCount = 7;

/// @brief Build a chord on every held note, so that single notes have something to arpeggiate.
/// @param chord A position in kArpChordNames. 0 returns the set as it is.
/// @return The set with the notes of the chords added behind their roots. Notes above 127 are left out.
inline HeldNotes withChords(const HeldNotes& set, int chord) {
    // Half steps above the root; 0 ends the list.
    constexpr std::array<std::array<int, 3>, kArpChordCount> kIntervals{
        {{0, 0, 0}, {7, 0, 0}, {4, 7, 0}, {3, 7, 0}, {4, 7, 10}, {3, 7, 10}, {5, 7, 0}}};
    HeldNotes out;
    const auto add = [&](const HeldNote& n) {
        const auto end = out.notes.begin() + out.count;
        if (out.count == HeldNotes::kCapacity) return;
        if (std::any_of(out.notes.begin(), end, [&](const HeldNote& o) { return o.note == n.note; })) return;
        out.notes[static_cast<std::size_t>(out.count++)] = n;
    };
    for (int i = 0; i < set.count; ++i) {
        const HeldNote root = set.notes[static_cast<std::size_t>(i)];
        add(root);
        for (const int up : kIntervals[static_cast<std::size_t>(std::clamp(chord, 0, kArpChordCount - 1))])
            if (up > 0 && root.note + up <= 127) add({static_cast<uint8_t>(root.note + up), root.velocity, root.reasons});
    }
    return out;
}

inline constexpr const char* kArpPatternNames[] = {"Up", "Down", "Up-down", "Random", "As played"};

// The ids are the preset file's keys.
inline const std::array<ParamInfo, 8> kArpParams{{
    {"on", "On", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"pattern", "Pattern", 0, 4, 0, "", ParamCurve::Linear, false, 1, kArpPatternNames, 5},
    {"rate", "Rate", 0, kStepRateCount - 1, kDefaultStepRate, "", ParamCurve::Linear, false, 1, kStepRateNames,
     kStepRateCount},
    {"octaves", "Octaves", 1, 4, 1, "", ParamCurve::Linear, false, 1},
    {"gate", "Gate", 0.1f, 1, 0.6f, "%", ParamCurve::Linear, false},
    {"swing", "Swing", 0, 0.75f, 0, "%", ParamCurve::Linear, false},
    {"hold", "Hold", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"chord", "Chord", 0, kArpChordCount - 1, 0, "", ParamCurve::Linear, false, 1, kArpChordNames, kArpChordCount},
}};

/// @brief Arpeggiator settings. The voice does the playing.
class Arpeggiator final : public ParamOwner {
public:
    enum Param { POn, PPattern, PRate, POctaves, PGate, PSwing, PHold, PChord, PCount };
    Arpeggiator() : ParamOwner(kArpParams) {}
    bool on() const { return flag(POn); }
    ArpPattern pattern() const { return static_cast<ArpPattern>(choice(PPattern)); }
};

}  // namespace synth
