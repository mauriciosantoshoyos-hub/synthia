// SPDX-License-Identifier: GPL-3.0-or-later
#include "midi/alsa_output.h"

#include <alsa/asoundlib.h>

namespace synth {

void AlsaMidiOutput::Closer::operator()(snd_seq_t* s) const { snd_seq_close(s); }

AlsaMidiOutput::AlsaMidiOutput() {
    snd_seq_t* raw = nullptr;
    if (snd_seq_open(&raw, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK) < 0) return;
    seq_.reset(raw);
    snd_seq_set_client_name(raw, "Synthia lights");
    port_ = snd_seq_create_simple_port(raw, "Lights", SND_SEQ_PORT_CAP_NO_EXPORT, SND_SEQ_PORT_TYPE_APPLICATION);
}

void AlsaMidiOutput::refresh() {
    ports_.clear();
    if (!seq_) return;
    for (const MidiSource& s : listPorts(seq_.get(), true)) ports_.emplace(s.name, s.address);
}

void AlsaMidiOutput::send(const std::string& device, const MidiEvent& e) {
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    if (e.type() == 0x90) snd_seq_ev_set_noteon(&ev, e.channel(), e.data1, e.data2);
    else if (e.type() == 0xB0) snd_seq_ev_set_controller(&ev, e.channel(), e.data1, e.data2);
    else return;
    sendDirect(device, ev);
}

void AlsaMidiOutput::send(const std::string& device, const std::vector<uint8_t>& sysEx) {
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    // ALSA copies the data and doesn't change it, but its interface asks for a plain pointer.
    snd_seq_ev_set_sysex(&ev, static_cast<unsigned>(sysEx.size()), const_cast<uint8_t*>(sysEx.data()));
    sendDirect(device, ev);
}

void AlsaMidiOutput::sendDirect(const std::string& device, snd_seq_event& ev) {
    if (!seq_ || port_ < 0) return;
    snd_seq_ev_set_source(&ev, port_);
    snd_seq_ev_set_direct(&ev);
    const auto [from, to] = ports_.equal_range(device);
    for (auto it = from; it != to; ++it) {
        snd_seq_ev_set_dest(&ev, it->second.client, it->second.port);
        // A device that was just unplugged gives an error here. Its lights are sent again when it comes back.
        snd_seq_event_output_direct(seq_.get(), &ev);
    }
}

}  // namespace synth
