// SPDX-License-Identifier: GPL-3.0-or-later
#include "midi/win_input.h"

#include "core/files.h"
#include "midi/held_keys.h"

#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>

namespace synth {
namespace {

double steadySeconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Port;
struct Arrived {
    Port* port;
    uint32_t packed;
    double time;
};

/// Windows calls back on a thread of its own, one per device perhaps, where hardly anything is allowed. The
/// messages wait here for our thread.
struct Inbox {
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Arrived> messages;
};

/// An input that is open. Windows keeps a pointer to it, so it never moves.
struct Port {
    std::string name;
    int copy = 0;  // counts devices with the same name
    Inbox* inbox = nullptr;
    HMIDIIN handle = nullptr;
    HeldKeys held{};

    Port() = default;
    Port(const Port&) = delete;
    Port& operator=(const Port&) = delete;
    ~Port() {
        if (!handle) return;
        midiInStop(handle);
        midiInReset(handle);
        midiInClose(handle);
        const std::lock_guard lock(inbox->mutex);
        std::erase_if(inbox->messages, [this](const Arrived& a) { return a.port == this; });
    }
};

void CALLBACK received(HMIDIIN, UINT kind, DWORD_PTR self, DWORD_PTR message, DWORD_PTR) {
    if (kind != MIM_DATA) return;
    auto* const port = reinterpret_cast<Port*>(self);
    {
        const std::lock_guard lock(port->inbox->mutex);
        port->inbox->messages.push_back({port, static_cast<uint32_t>(message), steadySeconds()});
    }
    port->inbox->wake.notify_one();
}

std::vector<std::string> inputNames() {
    std::vector<std::string> out;
    for (UINT i = 0; i < midiInGetNumDevs(); ++i) {
        MIDIINCAPSW caps{};
        out.push_back(midiInGetDevCapsW(i, &caps, sizeof caps) == MMSYSERR_NOERROR ? narrow(caps.szPname) : std::string{});
    }
    return out;
}

}  // namespace

std::optional<MidiEvent> fromWinMm(uint32_t packed) {
    const auto byte = [&](int i) { return static_cast<uint8_t>(packed >> (8 * i)); };
    const int type = byte(0) & 0xF0;
    if (type != 0x80 && type != 0x90 && type != 0xB0 && type != 0xE0) return std::nullopt;
    return MidiEvent{byte(0), static_cast<uint8_t>(byte(1) & 127), static_cast<uint8_t>(byte(2) & 127)};
}

std::string outputNameFor(const std::string& input) { return input.starts_with("MIDIIN") ? "MIDIOUT" + input.substr(6) : input; }

WinMidiInput::~WinMidiInput() {
    stopping_ = true;
    if (thread_.joinable()) thread_.join();
}

bool WinMidiInput::start(Sink sink) {
    sink_ = std::move(sink);
    thread_ = std::thread([this] { run(); });
    return true;
}

void WinMidiInput::select(const std::string& name) {
    const std::lock_guard lock(mutex_);
    selected_ = name;
}

std::vector<std::string> WinMidiInput::devices() const {
    const std::lock_guard lock(mutex_);
    return devices_;
}

std::vector<std::string> WinMidiInput::heard() const {
    const std::lock_guard lock(mutex_);
    return heard_;
}

void WinMidiInput::run() {
    Inbox inbox;
    std::vector<std::unique_ptr<Port>> open;
    std::string wanted;
    const auto plays = [&](const Port& p) { return wanted.empty() || p.name == wanted; };
    const auto letGo = [&](Port& p) {
        for (const MidiEvent& e : p.held.releaseAll()) sink_(e, p.name, true);
    };
    /// Open what is new and close what is gone. What stays is not interrupted.
    const auto look = [&] {
        const std::vector<std::string> names = inputNames();
        const auto copyOf = [&](std::size_t i) { return static_cast<int>(std::count(names.begin(), names.begin() + static_cast<std::ptrdiff_t>(i), names[i])); };
        bool changed = false;
        std::erase_if(open, [&](const std::unique_ptr<Port>& p) {
            if (std::count(names.begin(), names.end(), p->name) > p->copy) return false;
            letGo(*p);
            return changed = true;
        });
        for (std::size_t i = 0; i < names.size(); ++i) {
            const int copy = copyOf(i);
            if (names[i].empty() || std::any_of(open.begin(), open.end(), [&](const auto& p) { return p->name == names[i] && p->copy == copy; })) continue;
            auto port = std::make_unique<Port>();
            port->name = names[i];
            port->copy = copy;
            port->inbox = &inbox;
            if (midiInOpen(&port->handle, static_cast<UINT>(i), reinterpret_cast<DWORD_PTR>(&received), reinterpret_cast<DWORD_PTR>(port.get()), CALLBACK_FUNCTION) != MMSYSERR_NOERROR) {
                port->handle = nullptr;
                continue;
            }
            midiInStart(port->handle);
            open.push_back(std::move(port));
            changed = true;
        }
        {
            const std::lock_guard lock(mutex_);
            wanted = selected_;
            devices_.clear();
            heard_.clear();
            const auto addOnce = [](std::vector<std::string>& list, const std::string& name) {
                if (!name.empty() && std::find(list.begin(), list.end(), name) == list.end()) list.push_back(name);
            };
            for (const std::string& name : names) addOnce(devices_, name);
            for (const auto& p : open) addOnce(heard_, p->name);
        }
        // Keys that are down on a device that no longer plays would sound forever.
        for (const auto& p : open)
            if (!plays(*p)) letGo(*p);
        if (changed) ++changes_;
    };

    constexpr auto kPause = std::chrono::milliseconds(250);
    auto nextLook = std::chrono::steady_clock::now();
    while (!stopping_) {
        if (std::chrono::steady_clock::now() >= nextLook) {
            look();
            nextLook = std::chrono::steady_clock::now() + kPause;
        }
        std::deque<Arrived> messages;
        {
            std::unique_lock lock(inbox.mutex);
            inbox.wake.wait_until(lock, nextLook, [&] { return !inbox.messages.empty(); });
            messages.swap(inbox.messages);
        }
        for (const Arrived& a : messages) {
            auto e = fromWinMm(a.packed);
            if (!e) continue;
            e->time = a.time;
            const bool playing = plays(*a.port);
            if (playing) a.port->held.track(*e);
            sink_(*e, a.port->name, playing);
        }
    }
    for (const auto& p : open) letGo(*p);
}

}  // namespace synth
