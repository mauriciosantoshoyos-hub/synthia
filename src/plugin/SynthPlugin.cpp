// SPDX-License-Identifier: GPL-3.0-or-later
// DPF front end. Built only when SYNTH_WITH_DPF is defined and DPF headers exist.
#ifdef SYNTH_WITH_DPF
#include "DistrhoPlugin.hpp"
#include "DistrhoPluginInfo.h"
#include "engine/audio_engine.h"
#include "plugin/plugin_params.h"

START_NAMESPACE_DISTRHO

class SynthPlugin : public Plugin {
public:
    SynthPlugin() : Plugin(params_.count() > 0 ? 1 : 1, 0, 1) {
        eng_.prepare(getSampleRate() > 0 ? static_cast<float>(getSampleRate()) : 48000.f, 256);
        params_.bind(eng_);
    }

protected:
    const char* getLabel() const override { return "Synth"; }
    const char* getDescription() const override { return "1–8 voice software synthesizer"; }
    const char* getMaker() const override { return "Synth"; }
    const char* getLicense() const override { return "GPL-3.0-or-later"; }
    uint32_t getVersion() const override { return d_version(0, 8, 0); }
    int64_t getUniqueId() const override { return d_cconst('S', 'y', 'n', '1'); }

    void initParameter(uint32_t index, Parameter& parameter) override {
        if (static_cast<int>(index) >= params_.count()) return;
        parameter.hints = kParameterIsAutomatable;
        parameter.name = params_.id(static_cast<int>(index)).c_str();
        parameter.symbol = params_.id(static_cast<int>(index)).c_str();
        parameter.ranges.min = 0.f;
        parameter.ranges.max = 1.f;
        parameter.ranges.def = params_.get(static_cast<int>(index));
    }

    float getParameterValue(uint32_t index) const override {
        return params_.get(static_cast<int>(index));
    }
    void setParameterValue(uint32_t index, float value) override {
        params_.set(static_cast<int>(index), value);
    }

    void initState(uint32_t index, State& state) override {
        if (index == 0) {
            state.key = "preset";
            state.defaultValue = "{}";
        }
    }
    String getState(const char* key) const override {
        if (std::string(key) == "preset") return String(params_.stateJson().c_str());
        return String();
    }
    void setState(const char* key, const char* value) override {
        if (std::string(key) == "preset" && value) params_.restoreJson(value);
    }

    void run(const float**, float** outputs, uint32_t frames, const MidiEvent* midi, uint32_t midiCount) override {
        synth::MidiEvent evs[64];
        int n = 0;
        for (uint32_t i = 0; i < midiCount && n < 64; ++i) {
            if (midi[i].size < 1) continue;
            evs[n].status = midi[i].data[0];
            evs[n].data1 = midi[i].size > 1 ? midi[i].data[1] : 0;
            evs[n].data2 = midi[i].size > 2 ? midi[i].data[2] : 0;
            ++n;
        }
        TimePosition t = getTimePosition();
        if (t.bbt.valid) {
            eng_.clock().setBpm(static_cast<float>(t.bbt.beatsPerMinute));
            eng_.clock().setPlaying(t.playing);
        }
        eng_.process(outputs[0] ? outputs[0] : mix_, static_cast<int>(frames), evs, n);
        if (outputs[0] && outputs[1] && outputs[0] != outputs[1]) {
            // process writes interleaved stereo; deinterleave
        }
        (void)outputs;
    }

private:
    mutable synth::AudioEngine eng_;
    mutable synth::PluginParams params_;
    float mix_[4096]{};
};

Plugin* createPlugin() { return new SynthPlugin(); }

END_NAMESPACE_DISTRHO

#endif
