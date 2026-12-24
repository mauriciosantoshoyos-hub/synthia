// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace synth {

struct MidiEvent {
    uint8_t status = 0;
    uint8_t data1 = 0;
    uint8_t data2 = 0;
    /// Where in the block the event happens, in samples.
    int sampleOffset = 0;
    /// When the event arrived, in seconds on the host's steady clock. 0 means "at the start of the block".
    double time = 0.0;

    uint8_t type() const { return static_cast<uint8_t>(status & 0xF0); }
    uint8_t channel() const { return static_cast<uint8_t>(status & 0x0F); }  // 0-15; shown as 1-16
    bool isNoteOn() const { return type() == 0x90 && data2 > 0; }
    bool isNoteOff() const { return type() == 0x80 || (type() == 0x90 && data2 == 0); }
    bool isControl(int cc) const { return type() == 0xB0 && data1 == cc; }
    /// All sound off (120) or all notes off (123).
    bool isSilence() const { return isControl(120) || isControl(123); }
};

inline MidiEvent noteOnEvent(int channel, int note, int velocity) {
    return {static_cast<uint8_t>(0x90 | (channel & 15)), static_cast<uint8_t>(note & 127),
            static_cast<uint8_t>(velocity & 127)};
}
inline MidiEvent noteOffEvent(int channel, int note) {
    return {static_cast<uint8_t>(0x80 | (channel & 15)), static_cast<uint8_t>(note & 127), 0};
}

}  // namespace synth
