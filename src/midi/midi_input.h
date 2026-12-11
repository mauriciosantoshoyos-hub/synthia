// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/midi_event.h"
#include "engine/ring_buffer.h"

#include <string>
#include <vector>

namespace synth {

// Software MIDI source. Hardware ALSA/RtMidi arrives in a later phase.
class MidiInput {
public:
    void inject(const MidiEvent& ev) { queue_.push(ev); }

    int drain(MidiEvent* dest, int maxCount) {
        int n = 0;
        MidiEvent e{};
        while (n < maxCount && queue_.pop(e)) dest[n++] = e;
        return n;
    }

    void setDeviceName(const std::string& name) { device_ = name; }
    const std::string& deviceName() const { return device_; }

private:
    RingBuffer<MidiEvent, 256> queue_{};
    std::string device_{"Virtual"};
};

}  // namespace synth
