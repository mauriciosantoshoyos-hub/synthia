// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "modules/amp.h"
#include "modules/envelope.h"
#include "modules/mixer.h"
#include "modules/noise.h"
#include "modules/oscillator.h"
#include "modules/svf_filter.h"

#include <array>
#include <cstdint>

namespace synth {

/// Most notes that one track plays at once.
constexpr int kMaxNotes = 8;

/// @brief Everything that each sounding note needs for itself. What comes after it, the effects, is shared.
///
/// A track has kMaxNotes of these. The knobs belong to the first one, and the others take over its settings
/// before every block, so all of them always sound alike.
struct NoteCopy {
    Oscillator osc;
    Noise noise;
    Mixer mix;
    FilterBank filters;
    Envelope env;
    Amp amp;

    int note = -1;      // what it plays, or played last
    bool held = false;  // false once the note was let go, while it fades out
    uint32_t age = 0;   // counts up from note to note

    std::array<Module*, 6> modules() { return {&osc, &noise, &mix, &filters, &env, &amp}; }
    void prepare(float sampleRate, int maxBlock) {
        for (Module* m : modules()) m->prepare(sampleRate, maxBlock);
    }
    void reset() {
        for (Module* m : modules()) m->reset();
    }
    /// @brief Let the note fade out.
    void letGo() {
        env.noteOff();
        held = false;
    }
    /// @brief Take over the settings of another copy.
    void followSettingsOf(NoteCopy& first) {
        const auto from = first.modules(), to = modules();
        for (std::size_t i = 0; i < to.size(); ++i) to[i]->copyParams(*from[i]);
    }
};

/// @brief Choose the copy for a new note: the one that plays this note already, else a silent one, else the
/// quietest of those that fade out, else the one whose note is oldest.
/// @param count How many copies may be used.
inline int copyFor(int note, const std::array<NoteCopy, kMaxNotes>& copies, int count) {
    const auto at = [&](int i) -> const NoteCopy& { return copies[static_cast<std::size_t>(i)]; };
    for (int i = 0; i < count; ++i)
        if (at(i).note == note && at(i).env.active()) return i;
    const auto busyness = [&](int i) { return !at(i).env.active() ? 0 : at(i).held ? 2 : 1; };
    int best = 0;
    for (int i = 1; i < count; ++i) {
        const int a = busyness(i), b = busyness(best);
        const bool better = a == 1 && b == 1 ? at(i).env.level() < at(best).env.level() : at(i).age < at(best).age;
        if (a < b || (a == b && better)) best = i;
    }
    return best;
}

}  // namespace synth
