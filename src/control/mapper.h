// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "control/targets.h"
#include "engine/midi_event.h"

#include <mutex>
#include <string>
#include <vector>

namespace synth {

/// @brief A control that was used while the mapper was listening for one.
struct HeardControl {
    std::string port;
    ControlInput input;
};

/// @brief A message that sets a light, for the device at `port`.
struct DeviceMessage {
    std::string port;
    MidiEvent message;
};

/// @brief A fader that does nothing yet, because it hasn't reached the value on the screen.
struct WaitingFader {
    std::string control;
    std::string target;
    bool turnUp = false;
};

/// @brief Turns what controllers send into changes of the synth, and the synth's state into their lights.
///
/// handle() runs on the MIDI thread and the rest on the panel's. The audio thread never comes here, so a lock
/// may be used.
class ControlMapper {
public:
    explicit ControlMapper(ControlTargets& targets) : targets_(targets) {}

    /// @brief Choose the map for each connected device, by its port name.
    void use(std::map<std::string, ControlMap> mapByPort);

    /// @brief Act on a message.
    /// @return True when it was meant for a control, so that it must not play a note.
    bool handle(const MidiEvent& e, const std::string& port);

    /// @brief While listening, controls are only reported and change nothing.
    void listen(bool on);
    std::optional<HeardControl> takeHeard();
    /// @brief Return the ids of the targets that were pressed and need the panel's thread.
    std::vector<std::string> takePresses();
    std::optional<WaitingFader> takeWaiting();

    /// @brief Return the lights that changed, at most `most` of them: slow controllers lose bursts.
    std::vector<DeviceMessage> lightChanges(std::size_t most);
    /// @brief Send every light again, because the device was plugged in or messages got lost.
    void forgetLights();
    /// @brief Return the messages that turn every light off.
    std::vector<DeviceMessage> allDark() const;
    /// @brief Show the eight tracks that `track` is among, on controllers that show eight at a time.
    void showTrack(int track) { targets_.setBank(track / ControlTargets::kBankSize); }

private:
    struct Bound {
        ControlInput input;
        std::string name;
        const Target* target = nullptr;
        LightStyle style{};
        bool hasLight = false;
        int color = 0;        // for On and Off
        int colorBehind = 0;  // the same while the controller shows tracks 9 to 16
        int activeColor = 0;
        float last = -1.f;    // where the fader was, or -1
        float wrote = -1.f;   // the position we gave the target; anything else was set by someone else
        int sent = -1;        // the light it shows, packed; -1 for unknown
    };
    struct Device {
        std::string port;
        bool playsNotes = false;
        bool pickup = true;
        std::vector<Bound> controls;
    };

    void moveFader(Bound& b, float x, bool pickup);
    MidiEvent lightEvent(const Bound& b, Light state) const;

    ControlTargets& targets_;
    mutable std::mutex mutex_;
    std::vector<Device> devices_;
    bool listening_ = false;
    std::optional<HeardControl> heard_;
    std::vector<std::string> presses_;
    std::map<const Target*, std::string> ids_;
    std::optional<WaitingFader> waiting_;
};

}  // namespace synth
