// SPDX-License-Identifier: GPL-3.0-or-later
// The plugin around the engine, for VST3, CLAP and LV2 hosts. Built with -DSYNTH_WITH_DPF=ON.
#include "DistrhoPlugin.hpp"

#include "engine/audio_engine.h"
#include "plugin/plugin_params.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>

START_NAMESPACE_DISTRHO

namespace {

/// The parameter list is fixed, but DPF wants its length before the plugin exists.
uint32_t parameterCount() {
    static const uint32_t count = [] {
        const auto engine = std::make_unique<synth::AudioEngine>();
        return static_cast<uint32_t>(synth::PluginParams(*engine).count());
    }();
    return count;
}

uint32_t hintsFor(const synth::ParamInfo& p) {
    uint32_t hints = kParameterIsAutomatable;
    if (p.curve == synth::ParamCurve::Log) hints |= kParameterIsLogarithmic;
    if (p.step == 1.f) hints |= p.min == 0.f && p.max == 1.f ? kParameterIsBoolean | kParameterIsInteger : kParameterIsInteger;
    return hints;
}

/// Symbols may only hold letters, digits and underscores.
String symbolFor(const std::string& id) {
    std::string s = id;
    std::replace(s.begin(), s.end(), '.', '_');
    return String(s.c_str());
}

}  // namespace

class SynthiaPlugin : public Plugin {
public:
    SynthiaPlugin()
        : Plugin(parameterCount(), 0, 1), engine_(std::make_unique<synth::AudioEngine>()), params_(*engine_) {
        // Hosts already spread their tracks over the processor's cores, so start no threads of our own.
        engine_->tracks().limitWorkers(0);
        engine_->prepare(static_cast<float>(getSampleRate()), static_cast<int>(getBufferSize()));
    }

protected:
    const char* getLabel() const override { return "Synthia"; }
    const char* getDescription() const override { return "Multitimbral synthesizer with one to sixteen tracks, each of one to eight notes"; }
    const char* getMaker() const override { return DISTRHO_PLUGIN_BRAND; }
    const char* getLicense() const override { return "GPL-3.0-or-later"; }
    uint32_t getVersion() const override { return d_version(0, 9, 0); }

    void initParameter(uint32_t index, Parameter& p) override {
        const int i = static_cast<int>(index);
        const synth::ParamInfo& info = params_.info(i);
        p.hints = hintsFor(info);
        p.name = params_.name(i).c_str();
        p.symbol = symbolFor(params_.id(i));
        p.unit = std::strcmp(info.unit, "%") == 0 ? "" : info.unit;  // hosts see 0..1, not percent
        p.ranges.min = info.min;
        p.ranges.max = info.max;
        p.ranges.def = info.defaultValue;
    }
    float getParameterValue(uint32_t index) const override { return params_.get(static_cast<int>(index)); }
    void setParameterValue(uint32_t index, float value) override { params_.set(static_cast<int>(index), value); }

    void initState(uint32_t, State& state) override {
        state.key = "preset";
        state.defaultValue = "";
        state.hints = kStateIsOnlyForDSP;
    }
    String getState(const char* key) const override {
        return std::strcmp(key, "preset") == 0 ? String(params_.stateJson().c_str()) : String();
    }
    void setState(const char* key, const char* value) override {
        if (std::strcmp(key, "preset") == 0 && value[0]) params_.restoreJson(value);
    }

    void activate() override { engine_->reset(); }  // no echoes from before the host paused us
    void sampleRateChanged(double rate) override { engine_->prepare(static_cast<float>(rate), engine_->blockSize()); }

    void run(const float**, float** outputs, uint32_t frames, const MidiEvent* midi, uint32_t midiCount) override {
        const TimePosition& t = getTimePosition();
        engine_->clock().setPlaying(t.playing);
        if (t.bbt.valid) {
            engine_->clock().setHostBpm(t.bbt.beatsPerMinute);
            if (t.playing) engine_->clock().syncTo(hostBeat(t));
        }
        // The engine writes interleaved stereo, hosts want one buffer per side.
        uint32_t next = 0;
        for (uint32_t start = 0; start < frames; start += synth::kMaxBlock) {
            const uint32_t n = std::min<uint32_t>(synth::kMaxBlock, frames - start);
            int count = 0;
            for (; next < midiCount && midi[next].frame < start + n; ++next) {
                const MidiEvent& e = midi[next];
                if (e.size != 3 || count == static_cast<int>(events_.size())) continue;  // the engine uses no others
                const synth::MidiEvent message{e.data[0], e.data[1], e.data[2], static_cast<int>(e.frame - start), 0.0};
                if (synth::matters(message)) events_[static_cast<std::size_t>(count++)] = message;
            }
            engine_->process(mix_.data(), static_cast<int>(n), events_.data(), count);
            for (uint32_t i = 0; i < n; ++i) {
                outputs[0][start + i] = mix_[2 * i];
                outputs[1][start + i] = mix_[2 * i + 1];
            }
        }
    }

private:
    /// Return the host's position in quarter notes.
    static double hostBeat(const TimePosition& t) {
        const double perBar = static_cast<double>(t.bbt.beatsPerBar);
        const double beats = (t.bbt.bar - 1) * perBar + (t.bbt.beat - 1) + t.bbt.tick / t.bbt.ticksPerBeat;
        return beats * 4.0 / static_cast<double>(t.bbt.beatType);
    }

    std::unique_ptr<synth::AudioEngine> engine_;
    synth::PluginParams params_;
    std::array<float, synth::kMaxBlock * 2> mix_{};
    std::array<synth::MidiEvent, synth::kMaxEvents> events_{};

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SynthiaPlugin)
};

Plugin* createPlugin() { return new SynthiaPlugin(); }

END_NAMESPACE_DISTRHO
