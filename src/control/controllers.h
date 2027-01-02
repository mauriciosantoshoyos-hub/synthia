// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "control/mapper.h"

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace synth {

/// @brief The user's choice of a map per device, by port name. A device that isn't in it gets the map that fits.
using MapChoices = std::map<std::string, std::string>;
/// The choice of no map at all.
inline constexpr const char* kNoMap = "none";

/// @brief The connected controllers and their maps. Belongs to the panel's thread, except for mapper().
class Controllers {
public:
    Controllers(AudioEngine& engine, std::filesystem::path factoryDir, std::filesystem::path userDir)
        : targets_(engine), mapper_(targets_), store_(std::move(factoryDir), std::move(userDir)) {}

    /// @brief Say what is connected now, and which map each device should use. Cheap when nothing changed.
    void use(const std::vector<std::string>& devices, const MapChoices& choices);

    const std::vector<std::string>& devices() const { return devices_; }
    /// @brief Return the map a device uses, or nothing.
    const ControlMap* mapOf(const std::string& device) const;
    /// @brief Return the names of the controls that do `target` on any connected device, or nothing.
    std::string controlsFor(const std::string& target) const;

    /// @brief Assign the control that was heard. A device without a map gets one of its own.
    /// @param choices Changed when the device was set to use no map.
    /// @return The control's name, or nothing if the map couldn't be saved.
    std::optional<std::string> assign(const HeardControl& heard, const std::string& target, MapChoices& choices);
    /// @brief Take `target` off every connected device. Returns false when a map couldn't be saved.
    bool unassign(const std::string& target);
    /// @brief Change a device's map. Returns false when it couldn't be saved.
    bool change(const ControlMap& map);
    /// @brief Throw away the user's version of a device's map, so that the factory one is used again.
    bool restore(const std::string& device);
    /// @brief Add a map that came from somewhere else. Returns false if there is one with its name, which stays.
    bool add(const ControlMap& map);
    /// @brief Read the map files again, because they may have been edited.
    void reload();

    /// @brief Return the SysEx messages that a device needs when it is connected.
    std::vector<std::vector<uint8_t>> startMessages(const std::string& device) const;

    /// @brief Follow the panel: a controller that shows eight tracks shows those around the selected one, as soon as another
    /// one is selected. Once per frame.
    void followSelection(int track) {
        if (track != std::exchange(shownTrack_, track)) mapper_.showTrack(track);
    }

    const ControlTargets& targets() const { return targets_; }
    ControlMapper& mapper() { return mapper_; }
    const MapStore& maps() const { return store_; }

private:
    void apply();

    ControlTargets targets_;
    ControlMapper mapper_;
    MapStore store_;
    std::vector<std::string> devices_;
    MapChoices choices_;
    std::map<std::string, ControlMap> inUse_;  // by device
    int shownTrack_ = 0;
};

}  // namespace synth
