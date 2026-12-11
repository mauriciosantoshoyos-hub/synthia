// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_params.h"

#include "presets/preset_store.h"

namespace synth {

void PluginParams::addMod(int voice, const char* /*prefix*/, Module& m) {
    int n = 0;
    const ParamInfo* t = m.paramTable(n);
    for (int i = 0; i < n; ++i) {
        if (!t[i].automatable) continue;
        Slot s;
        s.id = "v" + std::to_string(voice) + "." + t[i].id;
        s.mod = &m;
        s.index = i;
        s.voice = voice;
        slots_.push_back(std::move(s));
    }
}

void PluginParams::addFx(int voice, Effect& fx) {
    int n = 0;
    const ParamInfo* t = fx.paramTable(n);
    for (int i = 0; i < n; ++i) {
        if (!t[i].automatable) continue;
        Slot s;
        s.id = "v" + std::to_string(voice) + "." + t[i].id;
        s.fx = &fx;
        s.index = i;
        s.voice = voice;
        slots_.push_back(std::move(s));
    }
}

void PluginParams::bind(AudioEngine& eng) {
    eng_ = &eng;
    slots_.clear();
    for (int v = 0; v < kMaxVoices; ++v) {
        Voice& voice = eng.voices().voice(v);
        addMod(v, "osc", voice.osc());
        addMod(v, "noise", voice.noise());
        addMod(v, "mix", voice.mix());
        addMod(v, "filt", voice.filters());
        addMod(v, "env", voice.env());
        addMod(v, "amp", voice.amp());
        addMod(v, "lfo1", voice.lfo1());
        addMod(v, "lfo2", voice.lfo2());
        addFx(v, voice.dist());
        addFx(v, voice.crush());
        addFx(v, voice.comp());
        addFx(v, voice.eq());
        addFx(v, voice.chorus());
        addFx(v, voice.flanger());
        addFx(v, voice.phaser());
        addFx(v, voice.tremolo());
        addFx(v, voice.delay());
        addFx(v, voice.reverb());
        Slot lv;
        lv.id = "v" + std::to_string(v) + ".mix.level";
        lv.mix = &eng.voices().mixer();
        lv.mixKind = 0;
        lv.voice = v;
        slots_.push_back(lv);
        Slot pan;
        pan.id = "v" + std::to_string(v) + ".mix.pan";
        pan.mix = &eng.voices().mixer();
        pan.mixKind = 1;
        pan.voice = v;
        slots_.push_back(pan);
    }
    Slot master;
    master.id = "master.level";
    master.mix = &eng.voices().mixer();
    master.mixKind = 2;
    slots_.push_back(master);
}

uint32_t PluginParams::hash(int i) const {
    uint32_t h = 2166136261u;
    for (unsigned char c : id(i)) {
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

float PluginParams::get(int i) const {
    const Slot& s = slots_.at(static_cast<size_t>(i));
    if (s.mod) return s.mod->param(s.index);
    if (s.fx) return s.fx->param(s.index);
    if (s.mix) {
        if (s.mixKind == 0) return s.mix->voiceLevelDb(s.voice);
        if (s.mixKind == 1) return s.mix->voicePan(s.voice);
        return s.mix->masterDb();
    }
    return 0.f;
}

void PluginParams::set(int i, float value) {
    Slot& s = slots_.at(static_cast<size_t>(i));
    if (s.mod) s.mod->setParam(s.index, value);
    else if (s.fx) s.fx->setParam(s.index, value);
    else if (s.mix) {
        if (s.mixKind == 0) s.mix->setVoiceLevelDb(s.voice, value);
        else if (s.mixKind == 1) s.mix->setVoicePan(s.voice, value);
        else s.mix->setMasterDb(value);
    }
}

std::string PluginParams::stateJson() {
    if (!eng_) return "{}";
    return dumpPreset(*eng_, "plugin");
}

bool PluginParams::restoreJson(const std::string& jsonText) {
    if (!eng_) return false;
    return applyPreset(*eng_, jsonText);
}

}  // namespace synth
