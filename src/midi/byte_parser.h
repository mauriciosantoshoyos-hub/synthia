// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/midi_event.h"

#include <cstdint>
#include <optional>

namespace synth {

/// @brief Turns the bytes that one MIDI device sends into messages.
///
/// Messages may leave out a status byte that repeats, and clock ticks may come in the middle of anything.
/// What the synth has no use for, such as SysEx, is skipped.
class MidiByteParser {
public:
    /// @brief Take the next byte.
    /// @return The message that it completes, if there is one.
    std::optional<MidiEvent> push(uint8_t byte) {
        if (byte >= 0xF8) return std::nullopt;  // clock and the like, which belongs to no message
        if (byte >= 0x80) {
            // 0xF0 and the other system messages end a repeated status. Without one, what follows them is skipped.
            status_ = byte < 0xF0 ? byte : uint8_t{0};
            count_ = 0;
            return std::nullopt;
        }
        if (status_ == 0) return std::nullopt;
        data_[count_++] = byte;
        const int type = status_ & 0xF0;
        const bool isShort = type == 0xC0 || type == 0xD0;
        if (count_ < (isShort ? 1 : 2)) return std::nullopt;
        count_ = 0;
        if (type != 0x80 && type != 0x90 && type != 0xB0 && type != 0xE0) return std::nullopt;
        return MidiEvent{status_, data_[0], data_[1]};
    }

private:
    uint8_t status_ = 0;  // 0 while there is none that data could belong to
    uint8_t data_[2]{};
    int count_ = 0;
};

}  // namespace synth
