// SPDX-License-Identifier: GPL-3.0-or-later
#include "control/targets.h"

#include "core/param_text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

namespace synth {
namespace {

const std::map<std::string, std::string>& partNames() {
    static const std::map<std::string, std::string> names{
        {"osc", "Oscillator"}, {"noise", "Noise"},    {"mix", "Mixer"},      {"lp", "Low-pass"},   {"hp", "High-pass"},
        {"bp", "Band-pass"},   {"filt", "Filters"},   {"env", "Envelope"},   {"amp", "Amp"},       {"lfo1", "LFO 1"},
        {"lfo2", "LFO 2"},     {"dist", "Distortion"}, {"crush", "Bitcrusher"}, {"comp", "Compressor"}, {"eq", "EQ"},
        {"ch", "Chorus"},      {"fl", "Flanger"},     {"ph", "Phaser"},      {"tr", "Tremolo"},    {"dl", "Delay"},
        {"rv", "Reverb"},      {"out", "Output"},     {"notes", "Notes"},    {"arp", "Arpeggiator"}, {"seq", "Sequencer"}};
    return names;
}

/// Return the module a parameter belongs to, in words.
std::string partName(const std::string& group, const std::string& paramId) {
    const std::string prefix = paramId.substr(0, paramId.find('.'));
    const auto byPrefix = partNames().find(prefix);
    const auto byGroup = partNames().find(group);
    if (paramId.find('.') != std::string::npos && prefix != "lfo" && byPrefix != partNames().end()) return byPrefix->second;
    return byGroup != partNames().end() ? byGroup->second : group;
}

bool isSwitch(const ParamInfo& p) { return p.step == 1.f && p.min == 0.f && p.max == 1.f && !p.choices; }

/// Return the next choice after `value`, starting over at the end.
float nextChoice(const ParamInfo& p, float value) { return value + p.step > p.max + 0.5f * p.step ? p.min : value + p.step; }

}  // namespace

ControlTargets::ControlTargets(AudioEngine& engine) : engine_(engine) {
    AudioEngine* const e = &engine_;
    for (int v = 0; v < kMaxTracks; ++v) {
        const std::string number = std::to_string(v + 1);
        addTrack("voice" + number, "Track " + number, [v] { return v; });
        e->tracks().track(v).forEachGroup([&](const char* group, ParamOwner& m) {
            for (int i = 0; i < m.paramCount(); ++i)
                ids_[{&m, i}] = "voice" + number + "." + group + "." + m.paramInfo(i).id;
        });
        const Looper& loop = e->tracks().track(v).looper();
        for (int i = 0; i < loop.paramCount(); ++i)
            ids_[{&loop, i}] = "voice" + number + ".loop." + loop.paramInfo(i).id;
    }
    addTrack("selected", "Selected track", [e] { return e->tracks().selectedIndex(); });
    for (int v = 0; v < kBankSize; ++v)
        addTrack("slot" + std::to_string(v + 1), "Track " + std::to_string(v + 1) + " or " + std::to_string(v + 1 + kBankSize), [this, v] { return v + kBankSize * bank(); });
    targets_["bank.switch"] = {Target::Kind::Switch, "Switch between tracks 1–8 and 9–16", "white", {}, false, [this] { return static_cast<float>(bank()); },
                               [this](float x) { setBank(x >= 0.5f ? 1 : 0); }, [this] { setBank(1 - bank()); },
                               [this, e] { return e->tracks().trackCount() <= kBankSize ? Light::Dark : bank() ? Light::On : Light::Off; }};

    const auto lit = [](bool on) { return on ? Light::On : Light::Off; };
    static const ParamInfo level{"level", "Level", kSilentDb, kMaxMixDb, 0, "dB", ParamCurve::Linear, false};
    static const ParamInfo tempo{"bpm", "Tempo", 40, 240, 120, "BPM", ParamCurve::Linear, false, 1};
    FinalMixer* const mix = &e->tracks().mixer();
    targets_["master.level"] = {Target::Kind::Value, "Master level", "white", {}, false,
                                [mix] { return paramToKnob(level, mix->masterDb()); },
                                [mix](float x) { mix->setMasterDb(knobToParam(level, x)); }, [mix] { mix->setMasterDb(0.f); },
                                [] { return Light::On; }};
    targets_["transport.tempo"] = {Target::Kind::Value, "Tempo", "white", {}, false,
                                   [e] { return paramToKnob(tempo, e->clock().bpm()); },
                                   [e](float x) { e->clock().setBpm(knobToParam(tempo, x)); },
                                   [e] { e->clock().setBpm(120.f); }, [] { return Light::On; }};
    targets_["transport.play"] = {Target::Kind::Switch, "Play and stop", "green", {}, false,
                                  [e] { return e->clock().playing() ? 1.f : 0.f; },
                                  [e](float x) { e->clock().setPlaying(x >= 0.5f); },
                                  [e] { e->clock().setPlaying(!e->clock().playing()); },
                                  [e, lit] { return lit(e->clock().playing()); }};
    targets_["transport.click"] = {Target::Kind::Switch, "Click", "yellow", {}, false,
                                   [e] { return e->metronome().on() ? 1.f : 0.f; },
                                   [e](float x) { e->metronome().setOn(x >= 0.5f); },
                                   [e] { e->metronome().setOn(!e->metronome().on()); },
                                   [e, lit] { return lit(e->metronome().on()); }};
    // Without a recorder, as in a plugin, these stay dark.
    const auto tape = [e, lit](bool (Recorder::*on)() const) -> std::function<Light()> {
        return [e, lit, on] {
            const Recorder* r = e->recorder();
            return r ? lit((r->*on)()) : Light::Dark;
        };
    };
    const auto recordMix = [e](bool on) {
        if (Recorder* r = e->recorder()) r->recordMix(on);
    };
    const auto playMix = [e](bool on) { e->playRecording(on); };
    const auto recording = [e] { return e->recorder() && e->recorder()->recordingMix(); };
    const auto playing = [e] { return e->recorder() && e->recorder()->playing(); };
    targets_["mix.record"] = {Target::Kind::Switch, "Record the mix", "red", {}, false, [recording] { return recording() ? 1.f : 0.f; },
                              [recordMix](float x) { recordMix(x >= 0.5f); }, [=] { recordMix(!recording()); },
                              tape(&Recorder::recordingMix)};
    targets_["mix.play"] = {Target::Kind::Switch, "Play the recording", "green", {}, false, [playing] { return playing() ? 1.f : 0.f; },
                            [playMix](float x) { playMix(x >= 0.5f); }, [=] { playMix(!playing()); }, tape(&Recorder::playing)};
    targets_["transport.panic"] = {Target::Kind::Action, "Panic", "red", {}, false, {}, {}, [e] { e->panic(); },
                                   [] { return Light::Off; }};
    Song* const song = &e->song();
    targets_["song.on"] = {Target::Kind::Switch, "Play the song", "green", {}, false, [song] { return song->on() ? 1.f : 0.f; },
                           [song](float x) { song->setOn(x >= 0.5f); }, [song] { song->setOn(!song->on()); }, [song] { return song->on() ? Light::On : Light::Off; }};
    targets_["song.repeat"] = {Target::Kind::Switch, "Repeat the song", "green", {}, false, [song] { return song->repeats() ? 1.f : 0.f; },
                               [song](float x) { song->setRepeats(x >= 0.5f); }, [song] { song->setRepeats(!song->repeats()); }, [song] { return song->repeats() ? Light::On : Light::Off; }};
    const auto songLight = [](auto on) -> std::function<Light()> { return [on] { return on() ? Light::On : Light::Off; }; };
    targets_["song.play"] = {Target::Kind::Switch, "Play or pause the song", "green", {}, false, [e] { return e->playingSong() ? 1.f : 0.f; },
                             [e](float x) { if ((x >= 0.5f) != e->playingSong()) e->playSong(x >= 0.5f); }, [e] { e->playSong(!e->playingSong()); }, songLight([e] { return e->playingSong(); })};
    targets_["song.faders"] = {Target::Kind::Switch, "Record fader moves", "red", {}, false, [song] { return song->recordsFaders() ? 1.f : 0.f; },
                               [song](float x) { song->setRecordsFaders(x >= 0.5f); }, [song] { song->setRecordsFaders(!song->recordsFaders()); }, songLight([song] { return song->recordsFaders(); })};
    const auto songAction = [&](const char* id, const char* name, std::function<void()> press) {
        targets_[id] = {Target::Kind::Action, name, "white", {}, false, {}, {}, std::move(press), [] { return Light::Off; }};
    };
    songAction("song.stop", "Stop the song", [e] { e->stopSong(); });
    songAction("song.start", "Go to the beginning of the song", [e] { e->seekSong(0.0); });
    songAction("song.end", "Go to the end of the song", [e] { e->seekSong(4.0 * e->song().end(e->tracks().trackCount())); });
    songAction("song.back", "Go back a bar", [e] { e->seekSong(barBefore(e->songPlace())); });
    songAction("song.forward", "Go forward a bar", [e] { e->seekSong(barAfter(e->songPlace())); });
    targets_["song.record"] = {Target::Kind::Switch, "Record the song", "red", {}, false, [e] { return e->recordingSong() ? 1.f : 0.f; },
                               [e](float x) { if ((x >= 0.5f) != e->recordingSong()) e->recordSong(x >= 0.5f); },
                               [e] { e->recordSong(!e->recordingSong()); }, [e] { return e->recordingSong() ? Light::On : Light::Off; }};
    targets_["master.mute"] = {Target::Kind::Switch, "Mute the full mix", "amber", {}, false, [e] { return e->muted() ? 1.f : 0.f; },
                               [e](float x) { e->setMuted(x >= 0.5f); }, [e] { e->setMuted(!e->muted()); }, [e] { return e->muted() ? Light::On : Light::Off; }};
    targets_["voices.add"] = {Target::Kind::Action, "Add a track", "white", {}, true, {}, {}, {},
                              [e] { return e->tracks().trackCount() < kMaxTracks ? Light::Off : Light::Dark; }};
    targets_["voices.add.mic"] = {Target::Kind::Action, "Add a mic track", "white", {}, true, {}, {}, {},
                                  [e] { return e->tracks().trackCount() < kMaxTracks ? Light::Off : Light::Dark; }};
    targets_["voices.remove"] = {Target::Kind::Action, "Remove the selected track", "white", {}, true, {}, {}, {},
                                 [e] { return e->tracks().trackCount() > 1 ? Light::Off : Light::Dark; }};
}

/// Add the targets of one track. `track` says which one, each time it is asked.
void ControlTargets::addTrack(const std::string& prefix, const std::string& label, const std::function<int()>& track) {
    AudioEngine* const e = &engine_;
    FinalMixer* const mix = &e->tracks().mixer();
    static const ParamInfo level{"level", "Level", kSilentDb, kMaxMixDb, 0, "dB", ParamCurve::Linear, false};
    /// A light stays dark while its track isn't in use.
    const auto light = [e, track](std::function<bool(int)> on) -> std::function<Light()> {
        return [e, track, on = std::move(on)] {
            const int v = track();
            return v >= e->tracks().trackCount() ? Light::Dark : on(v) ? Light::On : Light::Off;
        };
    };
    const auto addSwitch = [&](const char* id, const char* name, const char* color, std::function<bool(int)> get,
                               std::function<void(int, bool)> set) {
        targets_[prefix + id] = {Target::Kind::Switch, label + ": " + name, color, {}, false,
                                 [track, get] { return get(track()) ? 1.f : 0.f; },
                                 [track, set](float x) { set(track(), x >= 0.5f); },
                                 [track, get, set] { set(track(), !get(track())); }, light(get)};
    };
    const auto addAction = [&](const char* id, const char* name, const char* color, std::function<void()> press,
                               std::function<bool(int)> lit) {
        const bool onPanel = !press;
        targets_[prefix + id] = {Target::Kind::Action, label + ": " + name, color, {}, onPanel, {}, {}, std::move(press), light(std::move(lit))};
    };

    targets_[prefix + ".mixer.level"] = {Target::Kind::Value, label + ": Mixer level", "white", {}, false,
                                         [mix, track] { return paramToKnob(level, mix->trackLevelDb(track())); },
                                         [mix, track](float x) { mix->setTrackLevelDb(track(), knobToParam(level, x)); },
                                         [mix, track] { mix->setTrackLevelDb(track(), 0.f); }, light([](int) { return true; })};
    targets_[prefix + ".mixer.pan"] = {Target::Kind::Value, label + ": Mixer pan", "white", {}, false,
                                       [mix, track] { return 0.5f + 0.5f * mix->trackPan(track()); },
                                       [mix, track](float x) { mix->setTrackPan(track(), 2.f * x - 1.f); },
                                       [mix, track] { mix->setTrackPan(track(), 0.f); }, light([](int) { return true; })};
    addSwitch(".mixer.mute", "Mute", "amber", [mix](int v) { return mix->muted(v); }, [mix](int v, bool on) { mix->setMuted(v, on); });
    addSwitch(".mixer.solo", "Solo", "blue", [mix](int v) { return mix->soloed(v); }, [mix](int v, bool on) { mix->setSoloed(v, on); });
    addSwitch(".loop.record", "Record", "red", [e](int v) { return e->tracks().track(v).looper().recording(); },
              [e](int v, bool on) { e->record(v, on); });
    addSwitch(".loop.on", "Loop", "green", [e](int v) { return e->tracks().track(v).looper().on(); },
              [e](int v, bool on) { e->loop(v, on); });
    addAction(".loop.clear", "Clear the loop", "red", [e, track] {
        Track& t = e->tracks().track(track());
        t.clearLoop(t.looper().slot());
    }, [e](int v) { return e->tracks().track(v).loopFilled(e->tracks().track(v).looper().slot()); });
    addSwitch(".mic.hear", "Hear yourself", "green", [e](int v) { return e->tracks().track(v).mic().hears(); },
              [e](int v, bool on) { e->tracks().track(v).mic().setHears(on); });
    addAction(".loop.next", "Next loop", "white", [e, track] {
        Looper& loop = e->tracks().track(track()).looper();
        loop.select((loop.slot() + 1) % kLoopSlots);
    }, [e](int v) { return e->tracks().track(v).looper().slot() > 0; });
    addSwitch(".steps.play", "Play the sequencer", "green", [e](int v) { return e->playingSequencer(v); }, [e](int v, bool on) { e->playSequencer(v, on); });
    addSwitch(".steps.record", "Record steps", "red", [e](int v) { return e->tracks().track(v).seq().recording(); },
              [e](int v, bool on) { e->recordSteps(v, on); });
    addAction(".steps.rest", "Enter a rest", "white", [e, track] {
        Sequencer& seq = e->tracks().track(track()).seq();
        if (seq.recording()) seq.enterRest();
    }, [e](int v) { return e->tracks().track(v).seq().recording(); });
    addAction(".steps.clear", "Clear the steps", "red", [e, track] { e->tracks().track(track()).seq().clearSteps(); },
              [e](int v) { return e->tracks().track(v).seq().usedSteps() > 0; });
    addAction(".preset.next", "Next preset", "white", {}, [](int) { return false; });
    addAction(".preset.previous", "Previous preset", "white", {}, [](int) { return false; });
    if (prefix != "selected") {
        addAction(".select", "Select", "white", [e, track] { e->tracks().setSelected(track()); },
                  [e](int v) { return e->tracks().selectedIndex() == v; });
        targets_[prefix + ".select"].colorBehind = "sky";
    }
    for (int k = 0; k < kSeqSteps; ++k) {
        const auto seq = [e, track]() -> Sequencer& { return e->tracks().track(track()).seq(); };
        // A button stands for the first row, which every track has.
        const auto set = [seq, k](bool on) {
            SeqStep s = seq().step(k);
            s.on = on;
            seq().setStep(k, s);
        };
        targets_[prefix + ".steps." + std::to_string(k + 1)] = {
            Target::Kind::Switch, label + ": Step " + std::to_string(k + 1), "orange", {}, false,
            [seq, k] { return seq().step(k).on ? 1.f : 0.f; }, [set](float x) { set(x >= 0.5f); },
            [seq, set, k] { set(!seq().step(k).on); },
            [e, track, seq, k] {
                if (track() >= e->tracks().trackCount() || k >= seq().length()) return Light::Dark;
                if (seq().position() == k) return Light::Active;
                return seq().step(k).on ? Light::On : Light::Off;
            }};
    }
    addParams(prefix, label, track);
}

/// Add every parameter of a track's modules, its loop included.
void ControlTargets::addParams(const std::string& prefix, const std::string& label, const std::function<int()>& track) {
    // The same parameter of all tracks, so that a target can follow the selection.
    std::vector<std::array<ParamOwner*, kMaxTracks>> owners;
    std::vector<std::string> groups;
    for (int v = 0; v < kMaxTracks; ++v) {
        std::size_t g = 0;
        const auto take = [&](const char* group, ParamOwner& m) {
            if (v == 0) {
                owners.emplace_back();
                groups.emplace_back(group);
            }
            owners[g++][static_cast<std::size_t>(v)] = &m;
        };
        engine_.tracks().track(v).forEachGroup(take);
        take("loop", engine_.tracks().track(v).looper());
    }
    for (std::size_t g = 0; g < owners.size(); ++g) {
        for (int i = 0; i < owners[g][0]->paramCount(); ++i) {
            const ParamInfo& p = owners[g][0]->paramInfo(i);
            const std::string id = prefix + "." + groups[g] + "." + p.id;
            if (targets_.count(id)) continue;  // record and loop have more to do than to set a value
            const auto owner = [all = owners[g], track] { return all[static_cast<std::size_t>(track())]; };
            const std::string part = groups[g] == "loop" ? "Loop" : partName(groups[g], p.id);
            const bool sw = isSwitch(p);
            Target t;
            t.kind = sw ? Target::Kind::Switch : p.choices ? Target::Kind::Choice : Target::Kind::Value;
            const bool named = std::string(p.name) != "On" && std::string(p.name) != part;
            t.name = label + ": " + part + (named ? " " + std::string(p.name) : " on/off");
            t.position = [owner, i, &p] { return paramToKnob(p, owner()->param(i)); };
            t.move = [owner, i, &p](float x) { owner()->setParam(i, knobToParam(p, clampf(x, 0.f, 1.f))); };
            if (sw) t.press = [owner, i] { owner()->setParam(i, owner()->flag(i) ? 0.f : 1.f); };
            else if (p.choices) t.press = [owner, i, &p] { owner()->setParam(i, nextChoice(p, owner()->param(i))); };
            else t.press = [owner, i, &p] { owner()->setParam(i, p.defaultValue); };
            t.light = [this, track, owner, i, sw] {
                if (track() >= engine_.tracks().trackCount()) return Light::Dark;
                return !sw || owner()->flag(i) ? Light::On : Light::Off;
            };
            targets_[id] = std::move(t);
        }
    }
}

const Target* ControlTargets::find(const std::string& id) const {
    const auto it = targets_.find(id);
    return it == targets_.end() ? nullptr : &it->second;
}

std::string ControlTargets::idOf(const ParamOwner* owner, int index) const {
    const auto it = ids_.find({owner, index});
    return it == ids_.end() ? std::string{} : it->second;
}

std::string ControlTargets::followingSelection(const std::string& id) {
    const auto track = trackIn(id);
    return track ? "selected." + std::string(track->rest) : id;
}
std::string ControlTargets::forSlot(const std::string& id) {
    const auto track = trackIn(id);
    return track ? "slot" + std::to_string(track->track % kBankSize + 1) + "." + std::string(track->rest) : std::string{};
}
std::string ControlTargets::resolved(const std::string& id) const {
    const auto slot = trackIn(id, "slot");
    return slot ? trackId(slot->track + kBankSize * bank(), slot->rest) : id;
}
std::string ControlTargets::forTrack(const std::string& id, int track) {
    if (id.compare(0, 9, "selected.") != 0) return id;
    return "voice" + std::to_string(track + 1) + id.substr(8);
}

}  // namespace synth
