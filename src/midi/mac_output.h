// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/midi_event.h"

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace synth {

/// @brief Sends messages back to controllers on macOS, for their lights. The same functions as AlsaMidiOutput.
class MacMidiOutput {
public:
    MacMidiOutput() = default;
    MacMidiOutput(const MacMidiOutput&) = delete;
    MacMidiOutput& operator=(const MacMidiOutput&) = delete;
    ~MacMidiOutput();

    /// @brief Look devices up again from now on. Call it when MacMidiInput::changes() changes.
    void refresh() { found_.clear(); }
    /// @param device The name of the device's input. Its output has the same name on macOS.
    void send(const std::string& device, const MidiEvent& e);
    void send(const std::string& device, const std::vector<uint8_t>& sysEx);

private:
    uint32_t find(const std::string& device);
    void sendBytes(const std::string& device, std::span<const uint8_t> bytes);

    // These are what CoreMIDI calls references. 0 is none.
    uint32_t client_ = 0;
    uint32_t port_ = 0;
    std::map<std::string, uint32_t> found_;
};

}  // namespace synth
