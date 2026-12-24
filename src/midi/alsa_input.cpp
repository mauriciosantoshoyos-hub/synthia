// SPDX-License-Identifier: GPL-3.0-or-later
#include "midi/alsa_input.h"

#include <alsa/asoundlib.h>
#include <poll.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <iterator>
#include <map>

namespace synth {
namespace {

struct SeqCloser {
    void operator()(snd_seq_t* s) const { snd_seq_close(s); }
};
using SeqHandle = std::unique_ptr<snd_seq_t, SeqCloser>;

}  // namespace

std::vector<MidiSource> listPorts(snd_seq_t* seq, bool receiving) {
    const unsigned need = receiving ? SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE
                                    : SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ;
    std::vector<MidiSource> out;
    snd_seq_client_info_t* client;
    snd_seq_port_info_t* port;
    snd_seq_client_info_alloca(&client);
    snd_seq_port_info_alloca(&port);
    snd_seq_client_info_set_client(client, -1);
    while (snd_seq_query_next_client(seq, client) >= 0) {
        const int id = snd_seq_client_info_get_client(client);
        const bool hardware = snd_seq_client_info_get_type(client) == SND_SEQ_KERNEL_CLIENT;
        const std::string clientName = snd_seq_client_info_get_name(client);
        if (id == SND_SEQ_CLIENT_SYSTEM || id == snd_seq_client_id(seq) || clientName == "Midi Through") continue;
        snd_seq_port_info_set_client(port, id);
        snd_seq_port_info_set_port(port, -1);
        while (snd_seq_query_next_port(seq, port) >= 0) {
            if ((snd_seq_port_info_get_capability(port) & need) != need) continue;
            const std::string portName = snd_seq_port_info_get_name(port);
            const bool repeats = portName.compare(0, clientName.size(), clientName) == 0;
            out.push_back({{id, snd_seq_port_info_get_port(port)}, repeats ? portName : clientName + " " + portName, hardware});
        }
    }
    return out;
}

namespace {

bool isAnnouncement(const snd_seq_event_t& ev) {
    return ev.type == SND_SEQ_EVENT_PORT_START || ev.type == SND_SEQ_EVENT_PORT_CHANGE ||
           ev.type == SND_SEQ_EVENT_PORT_EXIT || ev.type == SND_SEQ_EVENT_CLIENT_EXIT;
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

ConnectionPlan planConnections(const std::set<MidiPort>& connected, const std::vector<MidiSource>& sources,
                               const std::string& wanted) {
    std::set<MidiPort> target;
    for (const MidiSource& s : sources)
        if (s.hardware || s.name == wanted) target.insert(s.address);
    ConnectionPlan plan;
    std::set_difference(connected.begin(), connected.end(), target.begin(), target.end(), std::back_inserter(plan.drop));
    std::set_difference(target.begin(), target.end(), connected.begin(), connected.end(), std::back_inserter(plan.add));
    return plan;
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

std::vector<std::string> AlsaMidiInput::heard() const {
    const std::lock_guard lock(mutex_);
    return heard_;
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

    std::set<MidiPort> connected;
    std::map<MidiPort, std::string> names;
    std::string wanted;
    // What isn't in `connected` was wired to us by hand, with aconnect or a patchbay, so it is meant to be heard.
    const auto plays = [&](const MidiPort& p) { return wanted.empty() || names[p] == wanted || !connected.count(p); };
    std::map<MidiPort, HeldKeys> held;  // by the device that sent them
    const auto letGo = [&](const auto& which) {
        for (auto& [source, keys] : held)
            if (which(source))
                for (const MidiEvent& e : keys.releaseAll()) sink_(e, names[source], true);
    };
    const auto everything = [](const MidiPort&) { return true; };
    const auto connect = [&] {
        const std::vector<MidiSource> sources = listPorts(seq.get(), false);
        {
            const std::lock_guard lock(mutex_);
            wanted = selected_;
            devices_.clear();
            for (const MidiSource& s : sources)
                if (std::find(devices_.begin(), devices_.end(), s.name) == devices_.end())
                    devices_.push_back(s.name);
        }
        const ConnectionPlan plan = planConnections(connected, sources, wanted);
        for (const MidiPort& p : plan.drop) {
            letGo([&](const MidiPort& source) { return source == p; });
            snd_seq_disconnect_from(seq.get(), port, p.client, p.port);
            connected.erase(p);
        }
        for (const MidiPort& p : plan.add) {
            // A port can vanish between listing and connecting. Its exit is announced, so skip it here.
            if (snd_seq_connect_from(seq.get(), port, p.client, p.port) >= 0) connected.insert(p);
        }
        names.clear();
        for (const MidiSource& s : sources) names[s.address] = s.name;
        {
            const std::lock_guard lock(mutex_);
            heard_.clear();
            for (const MidiPort& p : connected)
                if (std::find(heard_.begin(), heard_.end(), names[p]) == heard_.end()) heard_.push_back(names[p]);
        }
        // Keys that are down on a device that no longer plays would sound forever.
        letGo([&](const MidiPort& source) { return !plays(source); });
        if (!plan.drop.empty() || !plan.add.empty()) ++changes_;
    };
    /// Forget a port that is gone. The next one with the same address is a new connection.
    const auto forget = [&](const auto& gone) {
        letGo(gone);
        if (std::erase_if(connected, gone) > 0) ++changes_;
        std::erase_if(held, [&](const auto& entry) { return gone(entry.first); });
    };

    std::array<pollfd, 4> fds{};
    const int count = std::min(snd_seq_poll_descriptors_count(seq.get(), POLLIN), static_cast<int>(fds.size()));
    snd_seq_poll_descriptors(seq.get(), fds.data(), static_cast<unsigned>(count), POLLIN);
    while (!stopping_) {
        if (reconnect_.exchange(false)) connect();
        if (poll(fds.data(), static_cast<nfds_t>(count), 100) <= 0) continue;
        snd_seq_event_t* ev = nullptr;
        int got = 0;
        while ((got = snd_seq_event_input(seq.get(), &ev)) >= 0 && ev) {
            if (isAnnouncement(*ev)) {
                const int client = ev->data.addr.client, number = ev->data.addr.port;
                if (ev->type == SND_SEQ_EVENT_CLIENT_EXIT)
                    forget([&](const MidiPort& p) { return p.client == client; });
                if (ev->type == SND_SEQ_EVENT_PORT_EXIT)
                    forget([&](const MidiPort& p) { return p == MidiPort{client, number}; });
                reconnect_ = true;
            } else if (auto e = fromAlsa(*ev)) {
                e->time = steadySeconds();
                const MidiPort source{ev->source.client, ev->source.port};
                const bool playing = plays(source);
                if (playing) held[source].track(*e);
                sink_(*e, names[source], playing);
            }
        }
        if (got == -ENOSPC) letGo(everything);  // events were lost, and one of them may have been a note-off
    }
    letGo(everything);
}

}  // namespace synth
