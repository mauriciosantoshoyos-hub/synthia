// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/audio_engine.h"

#include <cstdint>
#include <string>
#include <vector>

namespace synth {

/// @brief The fixed list of parameters that a plugin host can automate.
///
/// It always covers all eight tracks, so the list never changes. Ids look like `v0.lp.cutoff` and
/// must stay the same once a plugin is released, because projects store automation by id.
class PluginParams {
public:
    explicit PluginParams(AudioEngine& eng);

    int count() const { return static_cast<int>(slots_.size()); }
    const std::string& id(int i) const { return slot(i).id; }
    /// The name a host shows, such as "Track 1 Low-pass cutoff".
    const std::string& name(int i) const { return slot(i).name; }
    /// Range, default and curve.
    const ParamInfo& info(int i) const { return slot(i).info; }
    /// A fixed number for formats that identify parameters by integer.
    uint32_t hash(int i) const;
    float get(int i) const;
    void set(int i, float value);

    std::string stateJson() const;
    bool restoreJson(const std::string& jsonText);

private:
    enum class Kind { Module, TrackLevel, TrackPan, Master };
    struct Slot {
        std::string id, name;
        ParamInfo info;
        Kind kind = Kind::Module;
        ParamOwner* owner = nullptr;
        int index = 0;
        int track = 0;
    };
    const Slot& slot(int i) const { return slots_.at(static_cast<std::size_t>(i)); }
    AudioEngine* eng_;
    std::vector<Slot> slots_;
};

}  // namespace synth
