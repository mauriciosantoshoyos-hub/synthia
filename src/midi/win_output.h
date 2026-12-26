// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/midi_event.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct HMIDIOUT__;

namespace synth {

/// @brief Sends messages back to controllers on Windows, for their lights. The same functions as AlsaMidiOutput.
///
/// A device is opened with its first message, so that other programs keep those that have no lights.
class WinMidiOutput {
public:
    /// @brief Close everything, so that devices are looked up again. Call it when WinMidiInput::changes() changes.
    void refresh() { open_.clear(); }
    /// @param device The name of the device's input.
    void send(const std::string& device, const MidiEvent& e);
    void send(const std::string& device, const std::vector<uint8_t>& sysEx);

private:
    struct Closer {
        void operator()(HMIDIOUT__* h) const;
    };
    HMIDIOUT__* find(const std::string& device);

    std::map<std::string, std::unique_ptr<HMIDIOUT__, Closer>> open_;  // nullptr for one that can't be opened
};

}  // namespace synth
