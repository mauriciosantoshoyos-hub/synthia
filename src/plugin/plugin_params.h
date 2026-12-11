// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/audio_engine.h"
#include "core/module.h"
#include "engine/final_mixer.h"
#include "fx/effect.h"

#include <cstdint>
#include <string>
#include <vector>

namespace synth {

// Curated, fixed host-parameter list (all 8 voices always).
class PluginParams {
public:
    void bind(AudioEngine& eng);
    int count() const { return static_cast<int>(slots_.size()); }
    const std::string& id(int i) const { return slots_.at(static_cast<size_t>(i)).id; }
    uint32_t hash(int i) const;
    float get(int i) const;
    void set(int i, float value);
    std::string stateJson();
    bool restoreJson(const std::string& jsonText);

private:
    struct Slot {
        std::string id;
        Module* mod = nullptr;
        Effect* fx = nullptr;
        FinalMixer* mix = nullptr;
        int index = 0;
        int mixKind = -1;  // 0 level, 1 pan, 2 master
        int voice = 0;
    };
    void addMod(int voice, const char* prefix, Module& m);
    void addFx(int voice, Effect& fx);
    AudioEngine* eng_ = nullptr;
    std::vector<Slot> slots_;
};

}  // namespace synth
