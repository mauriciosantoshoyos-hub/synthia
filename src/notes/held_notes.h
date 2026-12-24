// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>

namespace synth {

/// Reasons a note counts as held. A note stays in the set until every reason is gone.
enum HeldBy : uint8_t { kHeldByKey = 1, kHeldByPedal = 2, kHeldByLatch = 4, kHeldBySequencer = 8, kHeldByLoop = 16 };

struct HeldNote {
    uint8_t note = 0;
    uint8_t velocity = 0;
    uint8_t reasons = 0;
};

/// @brief The notes a voice is holding, oldest first (spec: "How note sources combine").
///
/// A small value type: each function below returns a changed copy.
struct HeldNotes {
    static constexpr int kCapacity = 32;
    std::array<HeldNote, kCapacity> notes{};
    int count = 0;

    bool empty() const { return count == 0; }
    const HeldNote& newest() const { return notes[static_cast<std::size_t>(count > 0 ? count - 1 : 0)]; }
};

/// @brief Report whether any note in `set` is held for one of `reasons`.
inline bool anyHeldBy(const HeldNotes& set, uint8_t reasons) {
    for (int i = 0; i < set.count; ++i)
        if (set.notes[static_cast<std::size_t>(i)].reasons & reasons) return true;
    return false;
}

/// @brief Drop `reasons` from every note, or only from `onlyNote` when it is 0 or more.
inline HeldNotes withoutReasons(const HeldNotes& set, uint8_t reasons, int onlyNote = -1) {
    HeldNotes out;
    for (int i = 0; i < set.count; ++i) {
        HeldNote n = set.notes[static_cast<std::size_t>(i)];
        if (onlyNote < 0 || n.note == onlyNote) n.reasons = static_cast<uint8_t>(n.reasons & ~reasons);
        if (n.reasons != 0) out.notes[static_cast<std::size_t>(out.count++)] = n;
    }
    return out;
}

/// @brief Add `note` as the newest one. If the set is full, the oldest note makes room.
/// @param reasons Why it is held; earlier reasons for the same note are kept.
inline HeldNotes withNote(const HeldNotes& set, uint8_t note, uint8_t velocity, uint8_t reasons) {
    HeldNotes out;
    uint8_t all = reasons;
    for (int i = 0; i < set.count; ++i) {
        const HeldNote& n = set.notes[static_cast<std::size_t>(i)];
        if (n.note == note) all = static_cast<uint8_t>(all | n.reasons);
        else out.notes[static_cast<std::size_t>(out.count++)] = n;
    }
    if (out.count == HeldNotes::kCapacity) {
        for (int i = 1; i < out.count; ++i)
            out.notes[static_cast<std::size_t>(i - 1)] = out.notes[static_cast<std::size_t>(i)];
        --out.count;
    }
    out.notes[static_cast<std::size_t>(out.count++)] = HeldNote{note, velocity, all};
    return out;
}

/// @brief Let go of the key for `note`. With `pedalDown`, the sustain pedal keeps it.
inline HeldNotes withKeyUp(const HeldNotes& set, uint8_t note, bool pedalDown) {
    HeldNotes marked = set;
    for (int i = 0; i < marked.count; ++i) {
        HeldNote& n = marked.notes[static_cast<std::size_t>(i)];
        if (pedalDown && n.note == note && (n.reasons & kHeldByKey))
            n.reasons = static_cast<uint8_t>(n.reasons | kHeldByPedal);
    }
    return withoutReasons(marked, kHeldByKey, note);
}

}  // namespace synth
