// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace synth {

struct MidiEvent {
    uint8_t status = 0;
    uint8_t data1 = 0;
    uint8_t data2 = 0;
    int sampleOffset = 0;

    uint8_t type() const { return static_cast<uint8_t>(status & 0xF0); }
    uint8_t channel() const { return static_cast<uint8_t>(status & 0x0F); }  // 0-15
    bool isNoteOn() const { return type() == 0x90 && data2 > 0; }
    bool isNoteOff() const { return type() == 0x80 || (type() == 0x90 && data2 == 0); }
};

struct ParamChange {
    uint8_t voice = 0;  // 0xFF = global / engine
    uint16_t param = 0;
    float value = 0.f;
};

}  // namespace synth
