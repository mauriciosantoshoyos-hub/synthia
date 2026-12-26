// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/midi_event.h"

#include <atomic>
#include <functional>
#include <future>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace synth {

/// @brief Reads MIDI keyboards and controllers on macOS. It does what AlsaMidiInput does, with the same functions.
///
/// Devices may come and go at any time, and other programs can keep using them.
class MacMidiInput {
public:
    /// See AlsaMidiInput::Sink.
    using Sink = std::function<void(const MidiEvent&, const std::string& device, bool plays)>;

    MacMidiInput() = default;
    MacMidiInput(const MacMidiInput&) = delete;
    MacMidiInput& operator=(const MacMidiInput&) = delete;
    ~MacMidiInput();

    bool start(Sink sink);
    const std::string& error() const { return error_; }
    void select(const std::string& name);
    std::vector<std::string> devices() const;
    std::vector<std::string> heard() const;
    int changes() const { return changes_; }

private:
    /// @param started Is told whether macOS lets us use MIDI.
    void run(std::promise<bool> started);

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
