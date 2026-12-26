// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/midi_event.h"

#include <bitset>
#include <vector>

namespace synth {

/// @brief Remembers which keys and pedals are down, so they can be let go when a device disappears.
class HeldKeys {
public:
    void track(const MidiEvent& e) {
        const std::size_t key = static_cast<std::size_t>(e.channel()) * 128 + e.data1;
        if (e.isNoteOn()) keys_.set(key);
        if (e.isNoteOff()) keys_.reset(key);
        if (e.isControl(64)) pedals_.set(static_cast<std::size_t>(e.channel()), e.data2 >= 64);
    }
    /// @brief Return the messages that let go of everything, and forget it all.
    std::vector<MidiEvent> releaseAll() {
        std::vector<MidiEvent> out;
        for (int c = 0; c < 16; ++c)
            if (pedals_.test(static_cast<std::size_t>(c))) out.push_back({static_cast<uint8_t>(0xB0 | c), 64, 0});
        for (int k = 0; k < 16 * 128; ++k)
            if (keys_.test(static_cast<std::size_t>(k))) out.push_back(noteOffEvent(k / 128, k % 128));
        keys_.reset();
        pedals_.reset();
        return out;
    }

private:
    std::bitset<16 * 128> keys_{};
    std::bitset<16> pedals_{};
};

}  // namespace synth
