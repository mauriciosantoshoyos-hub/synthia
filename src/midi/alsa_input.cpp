// SPDX-License-Identifier: GPL-3.0-or-later
#include "midi/alsa_input.h"

#include <alsa/asoundlib.h>
#include <poll.h>

#include <algorithm>
#include <array>
#include <chrono>

namespace synth {
namespace {

struct SeqCloser {
    void operator()(snd_seq_t* s) const { snd_seq_close(s); }
};
using SeqHandle = std::unique_ptr<snd_seq_t, SeqCloser>;

struct SourcePort {
    snd_seq_addr_t address;
    std::string name;
};

/// List every port that sends MIDI, except the system's, our own and ALSA's loopback.
std::vector<SourcePort> findSources(snd_seq_t* seq) {
    std::vector<SourcePort> out;
    snd_seq_client_info_t* client;
    snd_seq_port_info_t* port;
    snd_seq_client_info_alloca(&client);
    snd_seq_port_info_alloca(&port);
    snd_seq_client_info_set_client(client, -1);
    while (snd_seq_query_next_client(seq, client) >= 0) {
        const int id = snd_seq_client_info_get_client(client);
        const std::string clientName = snd_seq_client_info_get_name(client);
        if (id == SND_SEQ_CLIENT_SYSTEM || id == snd_seq_client_id(seq) || clientName == "Midi Through") continue;
        snd_seq_port_info_set_client(port, id);
        snd_seq_port_info_set_port(port, -1);
        while (snd_seq_query_next_port(seq, port) >= 0) {
            constexpr unsigned need = SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ;
            if ((snd_seq_port_info_get_capability(port) & need) != need) continue;
            const std::string portName = snd_seq_port_info_get_name(port);
            const bool repeats = portName.compare(0, clientName.size(), clientName) == 0;
            out.push_back({*snd_seq_port_info_get_addr(port), repeats ? portName : clientName + " " + portName});
        }
    }
    return out;
}

bool isAnnouncement(const snd_seq_event_t& ev) {
    return ev.type == SND_SEQ_EVENT_PORT_START || ev.type == SND_SEQ_EVENT_PORT_EXIT ||
           ev.type == SND_SEQ_EVENT_CLIENT_EXIT;
}

double steadySeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

MidiEvent message(int status, int channel, int data1, int data2) {
    return {static_cast<uint8_t>(status | (channel & 15)), static_cast<uint8_t>(std::clamp(data1, 0, 127)),
            static_cast<uint8_t>(std::clamp(data2, 0, 127))};
}

}  // namespace

std::optional<MidiEvent> fromAlsa(const snd_seq_event& ev) {
    switch (ev.type) {
        case SND_SEQ_EVENT_NOTEON:
            return message(0x90, ev.data.note.channel, ev.data.note.note, ev.data.note.velocity);
        case SND_SEQ_EVENT_NOTEOFF: return message(0x80, ev.data.note.channel, ev.data.note.note, 0);
        case SND_SEQ_EVENT_CONTROLLER:
            return message(0xB0, ev.data.control.channel, static_cast<int>(ev.data.control.param),
                           ev.data.control.value);
        case SND_SEQ_EVENT_PITCHBEND: {
            const int v = std::clamp(ev.data.control.value + 8192, 0, 16383);  // ALSA centers bend on 0
            return message(0xE0, ev.data.control.channel, v & 127, v >> 7);
        }
        default: return std::nullopt;
    }
}

void HeldKeys::track(const MidiEvent& e) {
    const std::size_t key = static_cast<std::size_t>(e.channel()) * 128 + e.data1;
    if (e.isNoteOn()) keys_.set(key);
    if (e.isNoteOff()) keys_.reset(key);
    if (e.isControl(64)) pedals_.set(e.channel(), e.data2 >= 64);
}

std::vector<MidiEvent> HeldKeys::releaseAll() {
    std::vector<MidiEvent> out;
    for (int c = 0; c < 16; ++c)
        if (pedals_.test(static_cast<std::size_t>(c))) out.push_back(message(0xB0, c, 64, 0));
    for (int k = 0; k < 16 * 128; ++k)
        if (keys_.test(static_cast<std::size_t>(k))) out.push_back(noteOffEvent(k / 128, k % 128));
    keys_.reset();
    pedals_.reset();
    return out;
}

AlsaMidiInput::~AlsaMidiInput() {
    stopping_ = true;
    if (thread_.joinable()) thread_.join();
}

bool AlsaMidiInput::start(Sink sink) {
    snd_seq_t* probe = nullptr;
    const int err = snd_seq_open(&probe, "default", SND_SEQ_OPEN_INPUT, SND_SEQ_NONBLOCK);
    if (err < 0) {
        error_ = snd_strerror(err);
        return false;
    }
    snd_seq_close(probe);
    sink_ = std::move(sink);
    thread_ = std::thread([this] { run(); });
    return true;
}

void AlsaMidiInput::select(const std::string& name) {
    const std::lock_guard lock(mutex_);
    selected_ = name;
    reconnect_ = true;
}

std::vector<std::string> AlsaMidiInput::devices() const {
    const std::lock_guard lock(mutex_);
    return devices_;
}

void AlsaMidiInput::run() {
    snd_seq_t* raw = nullptr;
    if (snd_seq_open(&raw, "default", SND_SEQ_OPEN_INPUT, SND_SEQ_NONBLOCK) < 0) return;
    const SeqHandle seq(raw);
    snd_seq_set_client_name(seq.get(), "Synthia");
    const int port = snd_seq_create_simple_port(seq.get(), "MIDI in",
                                                SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE,
                                                SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    if (port < 0) return;
    snd_seq_connect_from(seq.get(), port, SND_SEQ_CLIENT_SYSTEM, SND_SEQ_PORT_SYSTEM_ANNOUNCE);

    HeldKeys held;
    std::vector<snd_seq_addr_t> connected;
    const auto letGo = [&] {
        for (const MidiEvent& e : held.releaseAll()) sink_(e);
    };
    const auto connect = [&] {
        const std::vector<SourcePort> sources = findSources(seq.get());
        std::string wanted;
        {
            const std::lock_guard lock(mutex_);
            wanted = selected_;
            devices_.clear();
            for (const SourcePort& s : sources)
                if (std::find(devices_.begin(), devices_.end(), s.name) == devices_.end())
                    devices_.push_back(s.name);
        }
        for (const snd_seq_addr_t& a : connected) snd_seq_disconnect_from(seq.get(), port, a.client, a.port);
        connected.clear();
        for (const SourcePort& s : sources) {
            if (!wanted.empty() && s.name != wanted) continue;
            // A port can vanish between listing and connecting. Its exit is announced, so skip it here.
            if (snd_seq_connect_from(seq.get(), port, s.address.client, s.address.port) >= 0)
                connected.push_back(s.address);
        }
    };

    std::array<pollfd, 4> fds{};
    const int count = std::min(snd_seq_poll_descriptors_count(seq.get(), POLLIN), static_cast<int>(fds.size()));
    snd_seq_poll_descriptors(seq.get(), fds.data(), static_cast<unsigned>(count), POLLIN);
    while (!stopping_) {
        if (reconnect_.exchange(false)) {
            letGo();
            connect();
        }
        if (poll(fds.data(), static_cast<nfds_t>(count), 100) <= 0) continue;
        snd_seq_event_t* ev = nullptr;
        int got = 0;
        while ((got = snd_seq_event_input(seq.get(), &ev)) >= 0 && ev) {
            if (isAnnouncement(*ev)) {
                reconnect_ = true;
            } else if (auto e = fromAlsa(*ev)) {
                e->time = steadySeconds();
                held.track(*e);
                sink_(*e);
            }
        }
        if (got == -ENOSPC) letGo();  // events were lost, and one of them may have been a note-off
    }
    letGo();
}

}  // namespace synth
