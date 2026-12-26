// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "control/control_map.h"
#include "engine/audio_engine.h"

#include <functional>
#include <map>
#include <string>

namespace synth {

/// @brief One thing in the synth that a controller can be assigned to.
///
/// All functions may be called from any thread. What needs the panel's thread has `onPanel` set and no `press`.
struct Target {
    enum class Kind { Value, Choice, Switch, Action };
    Kind kind = Kind::Value;
    std::string name;                 // for people, such as "Track 1: Low-pass cutoff"
    std::string color = "white";      // a color that suits it, if the controller has colors
    bool onPanel = false;
    std::function<float()> position;  // where it stands, 0..1; not for an Action
    std::function<void(float)> move;  // put it somewhere, 0..1; not for an Action
    std::function<void()> press;      // what a button does to it
    std::function<Light()> light;
};

/// @brief Everything that can be assigned, by id.
///
/// Ids look like "voice1.mixer.level", "voice3.filters.lp.cutoff" or "transport.play". With "selected" instead
/// of a track, they mean the track that is selected on the panel. Map files hold these ids, so they never change.
class ControlTargets {
public:
    explicit ControlTargets(AudioEngine& engine);
    ControlTargets(const ControlTargets&) = delete;
    ControlTargets& operator=(const ControlTargets&) = delete;

    const Target* find(const std::string& id) const;
    const std::map<std::string, Target>& all() const { return targets_; }
    /// @brief Return the id of a parameter of one of the tracks, or an empty one.
    std::string idOf(const ParamOwner* owner, int index) const;

    /// @brief Return `id` for the selected track instead of a certain one, or the other way round.
    static std::string followingSelection(const std::string& id);
    static std::string forTrack(const std::string& id, int track);

private:
    void addTrack(const std::string& prefix, const std::string& label, const std::function<int()>& track);
    void addParams(const std::string& prefix, const std::string& label, const std::function<int()>& track);

    AudioEngine& engine_;
    std::map<std::string, Target> targets_;
    std::map<std::pair<const ParamOwner*, int>, std::string> ids_;
};

}  // namespace synth
