// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "control/control_map.h"
#include "control/track_id.h"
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
    std::string colorBehind{};        // another one for when the controller shows tracks 9 to 16, if it isn't the same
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
///
/// Controllers often have eight of everything. "slot3" is track 3 or track 11, depending on the bank that is chosen.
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
    /// @brief Return the id for the place on a controller that stands for a certain track, or nothing.
    static std::string forSlot(const std::string& id);

    /// @brief Return the id of the certain track that a slot stands for now. Others stay as they are.
    std::string resolved(const std::string& id) const;

    /// Tracks that a controller shows at a time.
    static constexpr int kBankSize = 8;
    /// @brief Return the bank that slots stand for: 0 for tracks 1 to 8, or 1 for the rest, if there are any.
    int bank() const { return engine_.tracks().trackCount() > kBankSize ? bank_.get() : 0; }
    void setBank(int bank) { bank_ = bank > 0 ? 1 : 0; }

private:
    void addTrack(const std::string& prefix, const std::string& label, const std::function<int()>& track);
    void addParams(const std::string& prefix, const std::string& label, const std::function<int()>& track);

    AudioEngine& engine_;
    Shared<int> bank_{0};
    std::map<std::string, Target> targets_;
    std::map<std::pair<const ParamOwner*, int>, std::string> ids_;
};

}  // namespace synth
