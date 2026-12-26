// SPDX-License-Identifier: GPL-3.0-or-later
#include "midi/mac_input.h"

#include "core/threads.h"
#include "midi/byte_parser.h"
#include "midi/held_keys.h"
#include "midi/mac_names.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <utility>

namespace synth {
namespace {

double steadySeconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

/// Bytes from one device.
struct Arrived {
    MIDIEndpointRef source;
    std::vector<uint8_t> bytes;
    double time;
};

/// macOS calls back on a thread of its own. The bytes wait here for our thread.
struct Inbox {
    std::mutex mutex;
    std::deque<Arrived> messages;
    CFRunLoopRef loop = nullptr;
    CFRunLoopSourceRef wake = nullptr;
};

/// A device that is listened to.
struct Port {
    MIDIEndpointRef source;
    std::string name;
    MidiByteParser parser{};
    HeldKeys held{};
};

void received(const MIDIPacketList* list, void* self, void* source) {
    auto& inbox = *static_cast<Inbox*>(self);
    const double now = steadySeconds();
    {
        const std::lock_guard lock(inbox.mutex);
        const MIDIPacket* packet = &list->packet[0];
        for (UInt32 i = 0; i < list->numPackets; ++i, packet = MIDIPacketNext(packet))
            inbox.messages.push_back({static_cast<MIDIEndpointRef>(reinterpret_cast<std::uintptr_t>(source)),
                                      std::vector<uint8_t>(packet->data, packet->data + packet->length), now});
    }
    CFRunLoopSourceSignal(inbox.wake);
    CFRunLoopWakeUp(inbox.loop);
}

void setupChanged(const MIDINotification*, void*) {}  // we look by ourselves, but macOS wants someone to tell

void callHandler(void* handler) { (*static_cast<std::function<void()>*>(handler))(); }

}  // namespace

MacMidiInput::~MacMidiInput() {
    stopping_ = true;
    if (thread_.joinable()) thread_.join();
}

bool MacMidiInput::start(Sink sink) {
    sink_ = std::move(sink);
    std::promise<bool> started;
    std::future<bool> ok = started.get_future();
    thread_ = std::thread([this, s = std::move(started)]() mutable { run(std::move(s)); });
    if (ok.get()) return true;
    error_ = "macOS doesn't give access to MIDI devices";
    return false;
}

void MacMidiInput::select(const std::string& name) {
    const std::lock_guard lock(mutex_);
    selected_ = name;
}

std::vector<std::string> MacMidiInput::devices() const {
    const std::lock_guard lock(mutex_);
    return devices_;
}

std::vector<std::string> MacMidiInput::heard() const {
    const std::lock_guard lock(mutex_);
    return heard_;
}

void MacMidiInput::run(std::promise<bool> started) {
    raiseThreadPriority();
    Inbox inbox;
    std::vector<Port> open;
    std::string wanted;
    const auto plays = [&](const Port& p) { return wanted.empty() || p.name == wanted; };
    const auto letGo = [&](Port& p) {
        for (const MidiEvent& e : p.held.releaseAll()) sink_(e, p.name, true);
    };

    std::function<void()> handle = [&] {
        std::deque<Arrived> messages;
        {
            const std::lock_guard lock(inbox.mutex);
            messages.swap(inbox.messages);
        }
        for (const Arrived& a : messages) {
            const auto port = std::find_if(open.begin(), open.end(), [&](const Port& p) { return p.source == a.source; });
            if (port == open.end()) continue;  // it was taken away meanwhile
            for (const uint8_t byte : a.bytes) {
                auto e = port->parser.push(byte);
                if (!e) continue;
                e->time = a.time;
                const bool playing = plays(*port);
                if (playing) port->held.track(*e);
                sink_(*e, port->name, playing);
            }
        }
    };
    CFRunLoopSourceContext context{};
    context.info = &handle;
    context.perform = callHandler;
    inbox.loop = CFRunLoopGetCurrent();
    inbox.wake = CFRunLoopSourceCreate(nullptr, 0, &context);
    CFRunLoopAddSource(inbox.loop, inbox.wake, kCFRunLoopDefaultMode);

    // macOS keeps the list of devices up to date only on the thread that made the program's first client, and only
    // while its run loop runs. So this thread makes it, and waits in the run loop.
    MIDIClientRef client = 0;
    MIDIPortRef input = 0;
    const bool ok = MIDIClientCreate(CFSTR("Synthia"), setupChanged, nullptr, &client) == noErr &&
                    MIDIInputPortCreate(client, CFSTR("Input"), received, &inbox, &input) == noErr;
    started.set_value(ok);

    /// Listen to what is new and forget what is gone. What stays is not interrupted.
    const auto look = [&] {
        std::vector<Port> found;
        for (ItemCount i = 0; i < MIDIGetNumberOfSources(); ++i) {
            const MIDIEndpointRef source = MIDIGetSource(i);
            if (std::string name = macPortName(source); !name.empty()) found.push_back({source, std::move(name)});
        }
        const auto has = [](const std::vector<Port>& list, const Port& p) {
            return std::any_of(list.begin(), list.end(), [&](const Port& other) { return other.source == p.source && other.name == p.name; });
        };
        bool changed = false;
        std::erase_if(open, [&](Port& p) {
            if (has(found, p)) return false;
            letGo(p);
            MIDIPortDisconnectSource(input, p.source);
            return changed = true;
        });
        for (const Port& p : found) {
            if (has(open, p) || MIDIPortConnectSource(input, p.source, reinterpret_cast<void*>(static_cast<std::uintptr_t>(p.source))) != noErr) continue;
            open.push_back(p);
            changed = true;
        }
        {
            const std::lock_guard lock(mutex_);
            wanted = selected_;
            devices_.clear();
            heard_.clear();
            const auto addOnce = [](std::vector<std::string>& list, const std::string& name) {
                if (std::find(list.begin(), list.end(), name) == list.end()) list.push_back(name);
            };
            for (const Port& p : found) addOnce(devices_, p.name);
            for (const Port& p : open) addOnce(heard_, p.name);
        }
        // Keys that are down on a device that no longer plays would sound forever.
        for (Port& p : open)
            if (!plays(p)) letGo(p);
        if (changed) ++changes_;
    };

    constexpr double kSecondsBetweenLooks = 0.25;
    while (ok && !stopping_) {
        look();
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, kSecondsBetweenLooks, false);
    }
    for (Port& p : open) letGo(p);
    if (input) MIDIPortDispose(input);
    if (client) MIDIClientDispose(client);
    CFRunLoopSourceInvalidate(inbox.wake);
    CFRelease(inbox.wake);
}

}  // namespace synth
