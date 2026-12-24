// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/midi_event.h"

#include <atomic>
#include <bitset>
#include <compare>
#include <functional>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

struct snd_seq_event;
typedef struct _snd_seq snd_seq_t;

namespace synth {

/// @brief Turn an ALSA sequencer event into a MIDI message, or nothing if the synth ignores it.
std::optional<MidiEvent> fromAlsa(const snd_seq_event& ev);

/// @brief Remembers which keys and pedals are down, so they can be let go when a device disappears.
class HeldKeys {
public:
    void track(const MidiEvent& e);
    /// @brief Return the messages that let go of everything, and forget it all.
    std::vector<MidiEvent> releaseAll();

private:
    std::bitset<16 * 128> keys_{};
    std::bitset<16> pedals_{};
};

/// @brief A port's address in the ALSA sequencer.
struct MidiPort {
    int client = 0;
    int port = 0;
    auto operator<=>(const MidiPort&) const = default;
};
struct MidiSource {
    MidiPort address;
    std::string name;
    bool hardware = true;  // false for a port that belongs to another program
};

/// @brief What to change so that exactly the wanted ports are connected.
struct ConnectionPlan {
    std::vector<MidiPort> drop;
    std::vector<MidiPort> add;
};
/// @brief Compare the connections with the ports that exist now.
///
/// Connections that are still right are left out, so playing one keyboard isn't interrupted when an
/// unrelated program or device comes or goes.
/// All hardware is heard. Other programs are only heard when they are chosen: one that drives a controller's
/// lights does it with notes, which would sound here as keys that are never let go.
/// @param wanted The device that was chosen to play on, or empty.
ConnectionPlan planConnections(const std::set<MidiPort>& connected, const std::vector<MidiSource>& sources,
                               const std::string& wanted);

/// @brief Return every port that sends MIDI, or every one that receives it.
///
/// The system's ports, ALSA's loopback and `seq`'s own are left out.
std::vector<MidiSource> listPorts(snd_seq_t* seq, bool receiving);

/// @brief Reads MIDI keyboards and controllers through the ALSA sequencer on its own thread.
///
/// Devices may come and go at any time. Other programs can keep using the same device.
class AlsaMidiInput {
public:
    /// @param device The name of the port that sent the event.
    /// @param plays  Whether the user wants to play notes on this device.
    using Sink = std::function<void(const MidiEvent&, const std::string& device, bool plays)>;

    AlsaMidiInput() = default;
    AlsaMidiInput(const AlsaMidiInput&) = delete;
    AlsaMidiInput& operator=(const AlsaMidiInput&) = delete;
    ~AlsaMidiInput();

    /// @brief Start listening.
    /// @param sink Receives every message, on the MIDI thread. It must not block.
    /// @return False when this system has no ALSA sequencer. error() then says why.
    bool start(Sink sink);
    const std::string& error() const { return error_; }

    /// @brief Play notes from the device with this name, or from all hardware if `name` is empty.
    ///
    /// Other hardware is still heard, because its knobs and pads may have been assigned to something.
    void select(const std::string& name);
    /// @brief Return every device and program that could be chosen.
    std::vector<std::string> devices() const;
    /// @brief Return the ones that are listened to now.
    std::vector<std::string> heard() const;
    /// @brief Return a number that changes whenever a device was plugged in or taken away.
    int changes() const { return changes_; }

private:
    void run();

    Sink sink_;
    std::string error_;
    std::thread thread_;
    std::atomic<bool> stopping_{false};
    std::atomic<bool> reconnect_{true};
    std::atomic<int> changes_{0};
    mutable std::mutex mutex_;  // guards the three below; the audio thread never touches them
    std::string selected_;
    std::vector<std::string> devices_;
    std::vector<std::string> heard_;
};

}  // namespace synth
