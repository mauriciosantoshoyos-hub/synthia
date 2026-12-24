// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin/plugin_params.h"

#include "presets/preset_store.h"

namespace synth {
namespace {

/// Both LFOs call their parameters "lfo.rate" and so on. In one flat list they need their own prefix.
std::string flatId(const std::string& group, const std::string& id) {
    if (group == "lfo1" || group == "lfo2") return group + id.substr(id.find('.'));
    return id;
}

/// On/off switches are not automated as knobs, but the spec lists the filters' and effects' switches.
bool exposed(const std::string& group, const ParamInfo& p) {
    if (group == "notes" || group == "arp" || group == "seq" || group == "noise") return false;
    const std::string id = p.id;
    const bool isSwitch = id.size() > 3 && id.compare(id.size() - 3, 3, ".on") == 0;
    return p.automatable || (isSwitch && group != "lfo1" && group != "lfo2");
}

}  // namespace

PluginParams::PluginParams(AudioEngine& eng) : eng_(&eng) {
    for (int v = 0; v < kMaxVoices; ++v) {
        const std::string prefix = "v" + std::to_string(v) + ".";
        const std::string label = "Voice " + std::to_string(v + 1) + " ";
        eng.voices().voice(v).forEachGroup([&](const char* key, ParamOwner& m) {
            for (int i = 0; i < m.paramCount(); ++i) {
                const ParamInfo& p = m.paramInfo(i);
                if (!exposed(key, p)) continue;
                const std::string id = flatId(key, p.id);
                const std::string part = id.substr(0, id.find('.'));
                slots_.push_back({prefix + id, label + part + " " + p.name, p, Kind::Module, &m, i, v});
            }
        });
        slots_.push_back({prefix + "mix.level", label + "level",
                          {"mix.level", "Level", kSilentDb, kMaxMixDb, 0, "dB"}, Kind::VoiceLevel, nullptr, 0, v});
        slots_.push_back(
            {prefix + "mix.pan", label + "pan", {"mix.pan", "Pan", -1, 1, 0, ""}, Kind::VoicePan, nullptr, 0, v});
    }
    slots_.push_back({"master.level", "Master level", {"master.level", "Master", kSilentDb, kMaxMixDb, 0, "dB"},
                      Kind::Master, nullptr, 0, 0});
}

uint32_t PluginParams::hash(int i) const {
    uint32_t h = 2166136261u;  // FNV-1a
    for (const char c : id(i)) h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
    return h;
}

float PluginParams::get(int i) const {
    const Slot& s = slot(i);
    const FinalMixer& mix = eng_->voices().mixer();
    switch (s.kind) {
        case Kind::Module: return s.owner->param(s.index);
        case Kind::VoiceLevel: return mix.voiceLevelDb(s.voice);
        case Kind::VoicePan: return mix.voicePan(s.voice);
        case Kind::Master: return mix.masterDb();
    }
    return 0.f;
}

void PluginParams::set(int i, float value) {
    const Slot& s = slot(i);
    const float v = sanitizeParam(s.info, value);
    FinalMixer& mix = eng_->voices().mixer();
    switch (s.kind) {
        case Kind::Module: s.owner->setParam(s.index, v); break;
        case Kind::VoiceLevel: mix.setVoiceLevelDb(s.voice, v); break;
        case Kind::VoicePan: mix.setVoicePan(s.voice, v); break;
        case Kind::Master: mix.setMasterDb(v); break;
    }
}

std::string PluginParams::stateJson() const { return dumpPreset(*eng_, "plugin"); }
bool PluginParams::restoreJson(const std::string& jsonText) { return applyPreset(*eng_, jsonText); }

}  // namespace synth
