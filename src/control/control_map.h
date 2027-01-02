// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace synth {

/// @brief What a button, pad, knob or fader sends.
struct ControlInput {
    enum class Kind { Note, Control };
    Kind kind = Kind::Control;
    int channel = 1;  // 1-16, as people count them
    int number = 0;   // 0-127
    bool operator==(const ControlInput&) const = default;
};

/// @brief What the synth says about a control, for the lights on the controller.
enum class Light {
    Dark,    // it does nothing now, such as the button of a track that isn't there
    Off,
    On,
    Active,  // it is at work at this moment, such as the step that is playing
};
constexpr int kLightCount = 4;

/// @brief How a controller is told to show one Light: a note or controller message with this channel and value.
struct LightMessage {
    int channel = 1;
    int value = 0;
    bool useColor = false;  // send the assignment's color instead of `value`
    bool operator==(const LightMessage&) const = default;
};
using LightStyle = std::array<LightMessage, kLightCount>;

/// @brief One physical control of a device.
struct DeviceControl {
    std::string name;
    ControlInput input;
    std::string light;  // which of the map's light styles it uses, or empty
    bool operator==(const DeviceControl&) const = default;
};

struct Assignment {
    std::string target;  // see ControlTargets
    std::string color;   // one of the map's colors, or empty for one that suits the target
    bool operator==(const Assignment&) const = default;
};

/// @brief A map file: a device, its controls, and what each of them does (spec: Controller maps).
struct ControlMap {
    std::string name;
    std::vector<std::string> ports;  // the map is for devices whose port name contains one of these, or is one after "="
    std::vector<std::vector<uint8_t>> start;  // SysEx messages to send when the device is connected
    bool playsNotes = false;         // keys without an assignment play notes
    bool pickup = true;              // a fader waits until it reaches the value on the screen
    bool banks = false;              // it was made since a controller can switch between tracks 1 to 8 and 9 to 16
    std::map<std::string, int> colors;
    std::map<std::string, LightStyle> lights;
    std::vector<DeviceControl> controls;
    std::map<std::string, Assignment> assignments;  // by the control's name
    bool operator==(const ControlMap&) const = default;

    bool fits(const std::string& port) const;
    const DeviceControl* find(const ControlInput& input) const;
    /// @brief Return the names of the controls that do `target`, separated by commas, or nothing.
    std::string controlsFor(const std::string& target) const;
};

/// @brief Return a name for a control that the map doesn't know, such as "Knob 21".
std::string inputName(const ControlInput& input);

/// @brief Return `map` with `input` as the only control for `target`. A control that is new to the map is added.
ControlMap assigned(ControlMap map, const ControlInput& input, const std::string& target);
/// @brief Return `map` with nothing assigned to `target`.
ControlMap unassigned(ControlMap map, const std::string& target);

/// @brief Return the user's version of a factory map with the switch for tracks 9 to 16, if it is from before there was one.
///
/// What still does the same as in the old factory map for "track 3" now does it for "track 3 or 11". What the user changed stays.
ControlMap withBanks(ControlMap own, const ControlMap& factory);

/// @brief Read a map file.
/// @param problem Receives what is wrong when nothing is returned.
std::optional<ControlMap> parseControlMap(const std::string& jsonText, std::string& problem);
std::string dumpControlMap(const ControlMap& map);

/// @brief The map files on disk: read-only ones that came with the program, and the user's own.
///
/// An own map with the same name as a factory one takes its place; deleting it brings the factory one back.
class MapStore {
public:
    struct Entry {
        ControlMap map;
        bool own = false;
        std::filesystem::path path;
    };

    MapStore(std::filesystem::path factoryDir, std::filesystem::path userDir);
    void scan();
    const std::vector<Entry>& maps() const { return maps_; }
    const Entry* find(const std::string& name) const;
    /// @brief Return a map made for a device, or nothing. The user's own maps come first.
    const Entry* forPort(const std::string& port) const;
    /// @brief Save to the user's folder. Returns false when the file can't be written.
    bool save(const ControlMap& map);
    bool remove(const std::string& name);
    /// Files that couldn't be read, and why.
    const std::vector<std::string>& problems() const { return problems_; }

private:
    std::filesystem::path factoryDir_, userDir_;
    std::vector<Entry> maps_;
    std::vector<std::string> problems_;
};

}  // namespace synth
