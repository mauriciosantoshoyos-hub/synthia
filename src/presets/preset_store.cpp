// SPDX-License-Identifier: GPL-3.0-or-later
#include "presets/preset_store.h"

#include "core/files.h"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <system_error>

namespace synth {
namespace fs = std::filesystem;
namespace {

using json = nlohmann::json;
constexpr const char* kInit = "Init";
constexpr const char* kExtension = ".json";

// Reading never throws: a missing or wrongly typed field simply counts as absent.

const json& member(const json& o, const char* key) {
    static const json none;
    if (!o.is_object()) return none;
    const auto it = o.find(key);
    return it == o.end() ? none : *it;
}

/// Read a number. Booleans count, because older presets store switches that way.
float number(const json& v, float fallback) {
    if (v.is_boolean()) return v.get<bool>() ? 1.f : 0.f;
    // Numbers that no float can hold would be undefined behavior to convert.
    return v.is_number() ? static_cast<float>(std::clamp(v.get<double>(), -1.0e30, 1.0e30)) : fallback;
}

int integer(const json& v, int fallback, int lo, int hi) {
    const float f = number(v, static_cast<float>(fallback));
    return std::isfinite(f) ? static_cast<int>(std::clamp(f, static_cast<float>(lo), static_cast<float>(hi)))
                            : fallback;
}

json dumpGroup(const ParamOwner& m) {
    json o = json::object();
    for (int i = 0; i < m.paramCount(); ++i) o[m.paramInfo(i).id] = m.param(i);
    return o;
}

void loadGroup(ParamOwner& m, const json& o) {
    for (int i = 0; i < m.paramCount(); ++i) {
        const ParamInfo& p = m.paramInfo(i);
        m.setParam(i, number(member(o, p.id), p.defaultValue));
    }
}

json dumpSteps(const Sequencer& seq) {
    json steps = json::array();
    for (int i = 0; i < kSeqSteps; ++i) {
        const SeqStep s = seq.step(i);
        steps.push_back({{"on", s.on}, {"note", s.note}, {"vel", s.vel}, {"gate", s.gate}});
    }
    return steps;
}

void loadSteps(Sequencer& seq, const json& steps) {
    seq.clearSteps();
    if (!steps.is_array()) return;
    for (int i = 0; i < std::min(kSeqSteps, static_cast<int>(steps.size())); ++i) {
        const json& s = steps[static_cast<std::size_t>(i)];
        seq.setStep(i, SeqStep{number(member(s, "on"), 0.f) >= 0.5f,
                               static_cast<uint8_t>(integer(member(s, "note"), 60, 0, 127)),
                               static_cast<uint8_t>(integer(member(s, "vel"), 100, 1, 127)),
                               number(member(s, "gate"), 0.5f)});
    }
}

json dumpVoice(Voice& v) {
    json j = json::object();
    v.forEachGroup([&](const char* key, ParamOwner& m) { j[key] = dumpGroup(m); });
    j["seq"]["steps"] = dumpSteps(v.seq());
    return j;
}

/// Load one voice. `j` may be null, which gives the default voice.
void loadVoice(Voice& v, const json& j) {
    v.forEachGroup([&](const char* key, ParamOwner& m) { loadGroup(m, member(j, key)); });
    loadSteps(v.seq(), member(member(j, "seq"), "steps"));
    // Presets from before the "notes" group kept these two next to the modules.
    if (member(j, "notes").is_null()) {
        v.notes().setParam(NoteSettings::PTrigger, number(member(j, "legato"), 0.f));
        v.notes().setParam(NoteSettings::PGlide, number(member(j, "glide"), 0.f));
    }
}

void applyJson(AudioEngine& eng, const json& j) {
    VoiceManager& voices = eng.voices();
    voices.setVoiceCount(integer(member(j, "voices"), 2, 1, kMaxVoices));
    voices.setRouting(integer(member(j, "routing"), 0, 0, 1) == 1 ? Routing::RoundRobin : Routing::ByChannel);
    eng.clock().setBpm(number(member(j, "bpm"), 120.f));

    const json& mixer = member(j, "mixer");
    const auto item = [](const json& list, int i) -> const json& {
        static const json none;
        return list.is_array() && i < static_cast<int>(list.size()) ? list[static_cast<std::size_t>(i)] : none;
    };
    voices.mixer().setMasterDb(number(member(mixer, "master"), 0.f));
    for (int i = 0; i < kMaxVoices; ++i) {
        voices.mixer().setVoiceLevelDb(i, number(item(member(mixer, "levels"), i), 0.f));
        voices.mixer().setVoicePan(i, number(item(member(mixer, "pans"), i), 0.f));
        loadVoice(voices.voice(i), item(member(j, "voice"), i));
    }
}

}  // namespace

void applyDefaults(AudioEngine& eng) { applyJson(eng, json::object()); }

std::string dumpPreset(AudioEngine& eng, const std::string& name) {
    VoiceManager& vm = eng.voices();
    json voices = json::array(), levels = json::array(), pans = json::array();
    for (int i = 0; i < kMaxVoices; ++i) {
        voices.push_back(dumpVoice(vm.voice(i)));
        levels.push_back(vm.mixer().voiceLevelDb(i));
        pans.push_back(vm.mixer().voicePan(i));
    }
    const json j = {
        {"name", name},
        {"voices", vm.voiceCount()},
        {"routing", static_cast<int>(vm.routing())},
        {"bpm", eng.clock().bpm()},
        {"mixer", {{"master", vm.mixer().masterDb()}, {"levels", levels}, {"pans", pans}}},
        {"voice", voices},
    };
    // Replacing broken text beats throwing: the name may come from a file name in any encoding.
    return j.dump(1, ' ', false, json::error_handler_t::replace);
}

bool applyPreset(AudioEngine& eng, const std::string& jsonText) {
    const json j = json::parse(jsonText, nullptr, false);
    if (!j.is_object()) return false;
    if (!j.contains("voice") && !j.contains("voices") && !j.contains("name")) return false;
    applyJson(eng, j);
    return true;
}

const char* presetMessage(PresetResult r) {
    switch (r) {
        case PresetResult::Ok: return "";
        case PresetResult::BadName: return "That name can't be used. Leave out / and a leading dot.";
        case PresetResult::NotFound: return "That preset no longer exists.";
        case PresetResult::AlreadyExists: return "You already have a preset with that name.";
        case PresetResult::FactoryPreset: return "Built-in presets can't be renamed or deleted. Use Save as.";
        case PresetResult::Unreadable: return "That preset file is damaged.";
        case PresetResult::WriteFailed: return "The preset couldn't be written. Is the disk full?";
    }
    return "";
}

bool validPresetName(const std::string& name) {
    if (name.empty() || name.size() > 100 || name.front() == '.' || name.front() == ' ' || name.back() == ' ')
        return false;
    return std::none_of(name.begin(), name.end(),
                        [](char c) { return c == '/' || c == '\\' || static_cast<unsigned char>(c) < 32; });
}

PresetStore::PresetStore(fs::path factoryDir, fs::path userDir)
    : factoryDir_(std::move(factoryDir)), userDir_(std::move(userDir)) {
    scan();
}

void PresetStore::scan() {
    std::set<std::string> found{kInit};
    for (const fs::path& dir : {factoryDir_, userDir_}) {
        std::error_code ec;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
            if (it->path().extension() == kExtension && validPresetName(it->path().stem().string()))
                found.insert(it->path().stem().string());
    }
    names_.assign(found.begin(), found.end());
    std::stable_sort(names_.begin(), names_.end(), [](const std::string& a, const std::string& b) {
        return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(), [](unsigned char x, unsigned char y) {
            return std::tolower(x) < std::tolower(y);
        });
    });
}

int PresetStore::index() const {
    const auto it = std::find(names_.begin(), names_.end(), current_);
    return it == names_.end() ? 0 : static_cast<int>(it - names_.begin());
}

fs::path PresetStore::userPath(const std::string& name) const { return userDir_ / (name + kExtension); }

bool PresetStore::isUserPreset(const std::string& name) const {
    std::error_code ec;
    return validPresetName(name) && fs::is_regular_file(userPath(name), ec);
}

fs::path PresetStore::find(const std::string& name) const {
    if (isUserPreset(name)) return userPath(name);
    std::error_code ec;
    const fs::path factory = factoryDir_ / (name + kExtension);
    return validPresetName(name) && fs::is_regular_file(factory, ec) ? factory : fs::path{};
}

PresetResult PresetStore::load(AudioEngine& eng, const std::string& name) {
    const fs::path path = find(name);
    if (path.empty() && name != kInit) return PresetResult::NotFound;
    const Snapshot before = edited(eng) ? Snapshot{current_, dumpPreset(eng, current_)} : replaced_;
    if (path.empty()) {
        applyDefaults(eng);
    } else {
        const auto text = readTextFile(path);
        if (!text || !applyPreset(eng, *text)) return PresetResult::Unreadable;
    }
    current_ = name;
    clean_ = dumpPreset(eng);
    replaced_ = before;
    return PresetResult::Ok;
}

bool PresetStore::edited(AudioEngine& eng) const { return !clean_.empty() && dumpPreset(eng) != clean_; }

void PresetStore::recover(AudioEngine& eng) {
    if (replaced_.name.empty()) return;
    const Snapshot back = replaced_;
    replaced_ = edited(eng) ? Snapshot{current_, dumpPreset(eng, current_)} : Snapshot{};
    applyPreset(eng, back.text);
    current_ = back.name;
    clean_ = "changed";  // no real preset looks like this, so the sound counts as edited until it is saved
}

PresetResult PresetStore::save(AudioEngine& eng, const std::string& name, bool replace) {
    if (!validPresetName(name)) return PresetResult::BadName;
    if (!replace && isUserPreset(name)) return PresetResult::AlreadyExists;
    if (!writeTextFile(userPath(name), dumpPreset(eng, name))) return PresetResult::WriteFailed;
    current_ = name;
    clean_ = dumpPreset(eng);
    scan();
    return PresetResult::Ok;
}

PresetResult PresetStore::rename(const std::string& from, const std::string& to) {
    if (!validPresetName(to)) return PresetResult::BadName;
    if (find(from).empty()) return PresetResult::NotFound;
    if (!isUserPreset(from)) return PresetResult::FactoryPreset;
    if (from == to) return PresetResult::Ok;
    if (isUserPreset(to)) return PresetResult::AlreadyExists;
    std::error_code ec;
    fs::rename(userPath(from), userPath(to), ec);
    if (ec) return PresetResult::WriteFailed;
    if (current_ == from) current_ = to;
    scan();
    return PresetResult::Ok;
}

PresetResult PresetStore::remove(const std::string& name) {
    if (find(name).empty()) return PresetResult::NotFound;
    if (!isUserPreset(name)) return PresetResult::FactoryPreset;
    std::error_code ec;
    fs::remove(userPath(name), ec);
    if (ec) return PresetResult::WriteFailed;
    if (current_ == name && find(name).empty()) current_ = kInit;
    scan();
    return PresetResult::Ok;
}

PresetResult PresetStore::step(AudioEngine& eng, int offset) {
    const int n = static_cast<int>(names_.size());
    const int i = ((index() + offset) % n + n) % n;
    return load(eng, names_[static_cast<std::size_t>(i)]);
}

}  // namespace synth
