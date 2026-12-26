// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/midi_event.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace synth {

/// @brief Turn a short message, as Windows packs it into a number, into a MIDI message, or nothing if the synth
/// ignores it.
std::optional<MidiEvent> fromWinMm(uint32_t packed);

/// @brief Return the output that belongs to a controller's input. Windows calls a device's second pair of ports
/// "MIDIIN2 (Name)" and "MIDIOUT2 (Name)".
std::string outputNameFor(const std::string& input);

/// @brief Reads MIDI keyboards and controllers on Windows. It does what AlsaMidiInput does, with the same functions.
///
/// Windows doesn't tell when devices come and go, so it looks four times a second. Most drivers let only one
/// program use a device. One that is taken is tried again until it is free.
class WinMidiInput {
public:
    /// See AlsaMidiInput::Sink.
    using Sink = std::function<void(const MidiEvent&, const std::string& device, bool plays)>;

    WinMidiInput() = default;
    WinMidiInput(const WinMidiInput&) = delete;
    WinMidiInput& operator=(const WinMidiInput&) = delete;
    ~WinMidiInput();

    bool start(Sink sink);
    const std::string& error() const { return error_; }
    void select(const std::string& name);
    std::vector<std::string> devices() const;
    std::vector<std::string> heard() const;
    int changes() const { return changes_; }

private:
    void run();

    Sink sink_;
    std::string error_;
    std::thread thread_;
    std::atomic<bool> stopping_{false};
    std::atomic<int> changes_{0};
    mutable std::mutex mutex_;  // guards the three below; the audio thread never touches them
    std::string selected_;
    std::vector<std::string> devices_;
    std::vector<std::string> heard_;
};

}  // namespace synth
