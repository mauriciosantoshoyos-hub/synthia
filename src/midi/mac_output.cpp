// SPDX-License-Identifier: GPL-3.0-or-later
#include "midi/mac_output.h"

#include "midi/mac_names.h"

#include <array>

namespace synth {

MacMidiOutput::~MacMidiOutput() {
    if (port_) MIDIPortDispose(port_);
    if (client_) MIDIClientDispose(client_);
}

uint32_t MacMidiOutput::find(const std::string& device) {
    if (const auto it = found_.find(device); it != found_.end()) return it->second;
    MIDIEndpointRef match = 0;
    for (ItemCount i = 0; i < MIDIGetNumberOfDestinations() && !match; ++i)
        if (const MIDIEndpointRef d = MIDIGetDestination(i); macPortName(d) == device) match = d;
    return found_.emplace(device, match).first->second;
}

void MacMidiOutput::sendBytes(const std::string& device, std::span<const uint8_t> bytes) {
    if (bytes.empty()) return;
    // Not before there is something to send: the program's first client has to be the one of MacMidiInput.
    if (!client_ && MIDIClientCreate(CFSTR("Synthia lights"), nullptr, nullptr, &client_) != noErr) client_ = 0;
    if (client_ && !port_ && MIDIOutputPortCreate(client_, CFSTR("Output"), &port_) != noErr) port_ = 0;
    const uint32_t to = find(device);
    if (!port_ || !to) return;
    // A list with one packet. Numbers of 32 bits, because the list must begin at an even address.
    std::vector<uint32_t> memory((sizeof(MIDIPacketList) + bytes.size()) / sizeof(uint32_t) + 1);
    auto* const list = reinterpret_cast<MIDIPacketList*>(memory.data());
    MIDIPacket* const first = MIDIPacketListInit(list);
    if (MIDIPacketListAdd(list, memory.size() * sizeof(uint32_t), first, 0, bytes.size(), bytes.data())) MIDISend(port_, to, list);
}

void MacMidiOutput::send(const std::string& device, const MidiEvent& e) { sendBytes(device, std::array{e.status, e.data1, e.data2}); }

void MacMidiOutput::send(const std::string& device, const std::vector<uint8_t>& sysEx) { sendBytes(device, sysEx); }

}  // namespace synth
