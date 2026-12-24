// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/midi_event.h"
#include "midi/alsa_input.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace synth {

/// @brief Sends messages back to controllers, for their lights. Belongs to one thread, which isn't the audio one.
///
/// It is a client of its own, so that sending never waits for the thread that reads.
class AlsaMidiOutput {
public:
    AlsaMidiOutput();

    /// @brief Look up the connected devices again. Call it when AlsaMidiInput::changes() changes.
    void refresh();
    /// @brief Send a message to the device with this name. Does nothing if there is none, or if it can't keep up.
    void send(const std::string& device, const MidiEvent& e);
    /// @brief Send a whole SysEx message, from F0 to F7.
    void send(const std::string& device, const std::vector<uint8_t>& sysEx);

private:
    struct Closer {
        void operator()(snd_seq_t* s) const;
    };
    void sendDirect(const std::string& device, snd_seq_event& ev);

    std::unique_ptr<snd_seq_t, Closer> seq_;
    int port_ = -1;
    std::multimap<std::string, MidiPort> ports_;
};

}  // namespace synth
