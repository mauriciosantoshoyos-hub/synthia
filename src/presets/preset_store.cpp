// SPDX-License-Identifier: GPL-3.0-or-later
#include "preset_store.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace synth {
namespace {

using json = nlohmann::json;

template <typename T>
json dumpP(const T& m) {
    int n = 0;
    const ParamInfo* t = m.paramTable(n);
    json o = json::object();
    for (int i = 0; i < n; ++i) o[t[i].id] = m.param(i);
    return o;
}

template <typename T>
void loadP(T& m, const json& o) {
    if (!o.is_object()) return;
    int n = 0;
    const ParamInfo* t = m.paramTable(n);
    for (int i = 0; i < n; ++i) {
        auto it = o.find(t[i].id);
        if (it != o.end() && it->is_number()) m.setParam(i, it->template get<float>());
    }
}

json dumpVoice(Voice& v) {
    json steps = json::array();
    for (int i = 0; i < 32; ++i) {
        const SeqStep& s = v.seq().step(i);
        steps.push_back({{"on", s.on}, {"note", s.note}, {"vel", s.vel}, {"gate", s.gate}});
    }
    json j = {
        {"legato", v.legato()},
        {"glide", v.glideSec()},
        {"osc", dumpP(v.osc())},
        {"noise", dumpP(v.noise())},
        {"mix", dumpP(v.mix())},
        {"filters", dumpP(v.filters())},
        {"env", dumpP(v.env())},
        {"amp", dumpP(v.amp())},
        {"lfo1", dumpP(v.lfo1())},
        {"lfo2", dumpP(v.lfo2())},
        {"dist", dumpP(v.dist())},
        {"crush", dumpP(v.crush())},
        {"comp", dumpP(v.comp())},
        {"eq", dumpP(v.eq())},
        {"chorus", dumpP(v.chorus())},
        {"flanger", dumpP(v.flanger())},
        {"phaser", dumpP(v.phaser())},
        {"tremolo", dumpP(v.tremolo())},
        {"delay", dumpP(v.delay())},
        {"reverb", dumpP(v.reverb())},
        {"arp", {{"on", v.arp().on()},
                 {"pattern", v.arp().pattern()},
                 {"octaves", v.arp().octaves()},
                 {"hold", v.arp().hold()}}},
        {"seq", {{"on", v.seq().on()},
                 {"length", v.seq().length()},
                 {"direction", v.seq().direction()},
                 {"steps", steps}}},
    };
    return j;
}

void loadVoice(Voice& v, const json& j) {
    if (!j.is_object()) return;
    if (j.contains("legato")) v.setLegato(j["legato"].get<bool>());
    if (j.contains("glide")) v.setGlide(j["glide"].get<float>());
    loadP(v.osc(), j.value("osc", json::object()));
    loadP(v.noise(), j.value("noise", json::object()));
    loadP(v.mix(), j.value("mix", json::object()));
    loadP(v.filters(), j.value("filters", json::object()));
    loadP(v.env(), j.value("env", json::object()));
    loadP(v.amp(), j.value("amp", json::object()));
    loadP(v.lfo1(), j.value("lfo1", json::object()));
    loadP(v.lfo2(), j.value("lfo2", json::object()));
    loadP(v.dist(), j.value("dist", json::object()));
    loadP(v.crush(), j.value("crush", json::object()));
    loadP(v.comp(), j.value("comp", json::object()));
    loadP(v.eq(), j.value("eq", json::object()));
    loadP(v.chorus(), j.value("chorus", json::object()));
    loadP(v.flanger(), j.value("flanger", json::object()));
    loadP(v.phaser(), j.value("phaser", json::object()));
    loadP(v.tremolo(), j.value("tremolo", json::object()));
    loadP(v.delay(), j.value("delay", json::object()));
    loadP(v.reverb(), j.value("reverb", json::object()));
    if (j.contains("arp")) {
        const json& a = j["arp"];
        v.arp().setOn(a.value("on", false));
        v.arp().setPattern(a.value("pattern", 0));
        v.arp().setOctaves(a.value("octaves", 1));
        v.arp().setHold(a.value("hold", false));
    }
    if (j.contains("seq")) {
        const json& s = j["seq"];
        v.seq().setOn(s.value("on", false));
        v.seq().setLength(s.value("length", 16));
        v.seq().setDirection(s.value("direction", 0));
        if (s.contains("steps") && s["steps"].is_array()) {
            int i = 0;
            for (const auto& st : s["steps"]) {
                if (i >= 32) break;
                SeqStep& d = v.seq().step(i++);
                d.on = st.value("on", false);
                d.note = static_cast<uint8_t>(st.value("note", 60));
                d.vel = static_cast<uint8_t>(st.value("vel", 100));
                d.gate = st.value("gate", 0.5f);
            }
        }
    }
}

}  // namespace

std::string dumpPreset(AudioEngine& eng, const std::string& name) {
    json voices = json::array();
    for (int i = 0; i < eng.voices().voiceCount(); ++i) voices.push_back(dumpVoice(eng.voices().voice(i)));
    json levels = json::array();
    json pans = json::array();
    for (int i = 0; i < kMaxVoices; ++i) {
        levels.push_back(eng.voices().mixer().voiceLevelDb(i));
        pans.push_back(eng.voices().mixer().voicePan(i));
    }
    json j = {
        {"name", name},
        {"voices", eng.voices().voiceCount()},
        {"routing", static_cast<int>(eng.voices().routing())},
        {"bpm", eng.clock().bpm()},
        {"playing", eng.clock().playing()},
        {"mixer", {{"master", eng.voices().mixer().masterDb()}, {"levels", levels}, {"pans", pans}}},
        {"voice", voices},
    };
    return j.dump(2);
}

bool applyPreset(AudioEngine& eng, const std::string& jsonText) {
    json j;
    try {
        j = json::parse(jsonText);
    } catch (...) {
        return false;
    }
    if (!j.is_object()) return false;
    try {
    if (j.contains("voices")) eng.voices().setVoiceCount(j["voices"].get<int>());
    if (j.contains("routing")) eng.voices().setRouting(static_cast<Routing>(j["routing"].get<int>()));
    if (j.contains("bpm")) eng.clock().setBpm(j["bpm"].get<float>());
    if (j.contains("playing")) eng.clock().setPlaying(j["playing"].get<bool>());
    if (j.contains("mixer")) {
        const json& m = j["mixer"];
        if (m.contains("master")) eng.voices().mixer().setMasterDb(m["master"].get<float>());
        if (m.contains("levels") && m["levels"].is_array()) {
            int i = 0;
            for (const auto& x : m["levels"]) {
                if (i >= kMaxVoices) break;
                eng.voices().mixer().setVoiceLevelDb(i++, x.get<float>());
            }
        }
        if (m.contains("pans") && m["pans"].is_array()) {
            int i = 0;
            for (const auto& x : m["pans"]) {
                if (i >= kMaxVoices) break;
                eng.voices().mixer().setVoicePan(i++, x.get<float>());
            }
        }
    }
    if (j.contains("voice") && j["voice"].is_array()) {
        int i = 0;
        for (const auto& vj : j["voice"]) {
            if (i >= kMaxVoices) break;
            loadVoice(eng.voices().voice(i++), vj);
        }
    }
    } catch (...) {
        return false;
    }
    return true;
}

bool savePresetFile(AudioEngine& eng, const std::filesystem::path& path, const std::string& name) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path);
    if (!out) return false;
    out << dumpPreset(eng, name);
    return static_cast<bool>(out);
}

bool loadPresetFile(AudioEngine& eng, const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    return applyPreset(eng, ss.str());
}

void PresetStore::addSearchPath(std::filesystem::path p) { paths_.push_back(std::move(p)); }

void PresetStore::scan() {
    names_.clear();
    for (const auto& dir : paths_) {
        if (!std::filesystem::is_directory(dir)) continue;
        for (const auto& e : std::filesystem::directory_iterator(dir)) {
            if (e.path().extension() == ".json") names_.push_back(e.path().stem().string());
        }
    }
    std::sort(names_.begin(), names_.end());
    names_.erase(std::unique(names_.begin(), names_.end()), names_.end());
    if (names_.empty()) names_.push_back("Init");
}

int PresetStore::index() const {
    auto it = std::find(names_.begin(), names_.end(), current_);
    if (it == names_.end()) return 0;
    return static_cast<int>(it - names_.begin());
}

std::filesystem::path PresetStore::find(const std::string& name) const {
    for (const auto& dir : paths_) {
        auto p = dir / (name + ".json");
        if (std::filesystem::exists(p)) return p;
    }
    return {};
}

bool PresetStore::load(AudioEngine& eng, const std::string& name) {
    if (name == "Init" && find(name).empty()) {
        init(eng);
        current_ = "Init";
        return true;
    }
    auto p = find(name);
    if (p.empty()) return false;
    if (!loadPresetFile(eng, p)) return false;
    current_ = name;
    return true;
}

bool PresetStore::save(AudioEngine& eng, const std::string& name, const std::filesystem::path& dir) {
    if (name.empty()) return false;
    auto p = dir / (name + ".json");
    if (!savePresetFile(eng, p, name)) return false;
    current_ = name;
    scan();
    return true;
}

bool PresetStore::rename(const std::string& from, const std::string& to) {
    auto p = find(from);
    if (p.empty() || to.empty()) return false;
    auto dest = p.parent_path() / (to + ".json");
    std::error_code ec;
    std::filesystem::rename(p, dest, ec);
    if (ec) return false;
    if (current_ == from) current_ = to;
    scan();
    return true;
}

bool PresetStore::remove(const std::string& name) {
    auto p = find(name);
    if (p.empty()) return false;
    std::error_code ec;
    std::filesystem::remove(p, ec);
    if (ec) return false;
    if (current_ == name) current_ = "Init";
    scan();
    return true;
}

void PresetStore::init(AudioEngine& eng) {
    AudioEngine fresh;
    fresh.prepare(eng.sampleRate() > 0 ? eng.sampleRate() : 48000.f, eng.blockSize() > 0 ? eng.blockSize() : 256);
    applyPreset(eng, dumpPreset(fresh, "Init"));
    current_ = "Init";
}

bool PresetStore::next(AudioEngine& eng) {
    if (names_.empty()) return false;
    int i = (index() + 1) % static_cast<int>(names_.size());
    return load(eng, names_[static_cast<size_t>(i)]);
}

bool PresetStore::prev(AudioEngine& eng) {
    if (names_.empty()) return false;
    int i = (index() - 1 + static_cast<int>(names_.size())) % static_cast<int>(names_.size());
    return load(eng, names_[static_cast<size_t>(i)]);
}

}  // namespace synth
