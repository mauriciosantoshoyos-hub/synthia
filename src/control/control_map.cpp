// SPDX-License-Identifier: GPL-3.0-or-later
#include "control/control_map.h"

#include "control/track_id.h"
#include "core/files.h"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <sstream>
#include <system_error>

namespace synth {
namespace fs = std::filesystem;
namespace {

using json = nlohmann::ordered_json;  // a person may edit these files, so they keep their order

constexpr const char* kLightNames[kLightCount] = {"dark", "off", "on", "active"};
constexpr const char* kColorWord = "color";

std::string text(const json& o, const char* key) {
    const auto it = o.find(key);
    return it != o.end() && it->is_string() ? it->get<std::string>() : std::string{};
}
int whole(const json& o, const char* key, int fallback, int lo, int hi) {
    const auto it = o.find(key);
    if (it == o.end() || !it->is_number()) return fallback;
    return static_cast<int>(std::clamp(it->get<double>(), static_cast<double>(lo), static_cast<double>(hi)));
}
bool flag(const json& o, const char* key, bool fallback) {
    const auto it = o.find(key);
    return it != o.end() && it->is_boolean() ? it->get<bool>() : fallback;
}

LightStyle parseStyle(const json& j) {
    LightStyle style{};
    for (int i = 0; i < kLightCount; ++i) {
        const auto it = j.is_object() ? j.find(kLightNames[i]) : j.end();
        if (!j.is_object() || it == j.end() || !it->is_object()) continue;
        style[static_cast<std::size_t>(i)] = {whole(*it, "channel", 1, 1, 16), whole(*it, "value", 0, 0, 127),
                                              text(*it, "value") == kColorWord};
    }
    return style;
}

json dumpStyle(const LightStyle& style) {
    json j = json::object();
    for (int i = 0; i < kLightCount; ++i) {
        const LightMessage& m = style[static_cast<std::size_t>(i)];
        j[kLightNames[i]]["channel"] = m.channel;
        if (m.useColor) j[kLightNames[i]]["value"] = kColorWord;
        else j[kLightNames[i]]["value"] = m.value;
    }
    return j;
}

bool validFileName(const std::string& name) {
    return !name.empty() && name.size() <= 100 && name.front() != '.' && storableName(name) &&
           std::none_of(name.begin(), name.end(),
                        [](char c) { return c == '/' || c == '\\' || static_cast<unsigned char>(c) < 32; });
}

/// Read a SysEx message written as hex bytes, such as "F0 47 7F F7". Returns an empty one if it isn't valid.
std::vector<uint8_t> parseSysEx(const std::string& hex) {
    std::istringstream words(hex);
    std::vector<uint8_t> out;
    for (std::string w; words >> w;) {
        if (w.size() != 2 || w.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return {};
        out.push_back(static_cast<uint8_t>(std::stoi(w, nullptr, 16)));
    }
    constexpr std::size_t kLongest = 256;
    if (out.size() < 3 || out.size() > kLongest || out.front() != 0xF0 || out.back() != 0xF7) return {};
    const bool clean = std::all_of(out.begin() + 1, out.end() - 1, [](uint8_t b) { return b < 0x80; });
    return clean ? out : std::vector<uint8_t>{};
}
std::string dumpSysEx(const std::vector<uint8_t>& message) {
    constexpr const char* kDigits = "0123456789ABCDEF";
    std::string out;
    for (const uint8_t b : message) out += std::string(out.empty() ? "" : " ") + kDigits[b >> 4] + kDigits[b & 15];
    return out;
}

/// Device names may hold any character. A file name may not.
std::string fileName(std::string name) {
    for (char& c : name)
        if (c == '/' || c == '\\' || static_cast<unsigned char>(c) < 32) c = '-';
    if (!name.empty() && name.front() == '.') name.front() = '-';
    return validFileName(name) ? name : "map";
}

}  // namespace

bool ControlMap::fits(const std::string& port) const {
    return std::any_of(ports.begin(), ports.end(), [&](const std::string& p) {
        if (p.starts_with('=')) return port == p.substr(1);  // the whole name, where a part of it would fit too much
        return !p.empty() && port.find(p) != std::string::npos;
    });
}

const DeviceControl* ControlMap::find(const ControlInput& input) const {
    const auto it = std::find_if(controls.begin(), controls.end(), [&](const DeviceControl& c) { return c.input == input; });
    return it == controls.end() ? nullptr : &*it;
}

std::string ControlMap::controlsFor(const std::string& target) const {
    std::string out;
    for (const DeviceControl& c : controls) {
        const auto it = assignments.find(c.name);
        if (it == assignments.end() || it->second.target != target) continue;
        out += (out.empty() ? "" : ", ") + c.name;
    }
    return out;
}

std::string inputName(const ControlInput& input) {
    const std::string base = (input.kind == ControlInput::Kind::Note ? "Button " : "Knob ") + std::to_string(input.number);
    return input.channel == 1 ? base : base + " on channel " + std::to_string(input.channel);
}

ControlMap assigned(ControlMap map, const ControlInput& input, const std::string& target) {
    map = unassigned(std::move(map), target);
    if (!map.find(input)) map.controls.push_back({inputName(input), input, {}});
    map.assignments[map.find(input)->name] = {target, {}};
    return map;
}

ControlMap unassigned(ControlMap map, const std::string& target) {
    std::erase_if(map.assignments, [&](const auto& a) { return a.second.target == target; });
    return map;
}

ControlMap withBanks(ControlMap own, const ControlMap& factory) {
    if (own.banks || !factory.banks) return own;
    own.banks = true;
    for (const auto& [control, a] : factory.assignments) {
        const auto mine = own.assignments.find(control);
        if (const auto slot = trackIn(a.target, "slot")) {
            if (mine != own.assignments.end() && mine->second.target == trackId(slot->track, slot->rest)) mine->second.target = a.target;
            continue;
        }
        if (a.target != "bank.switch" || mine != own.assignments.end()) continue;
        const auto button = std::find_if(factory.controls.begin(), factory.controls.end(), [&](const DeviceControl& c) { return c.name == control; });
        if (button == factory.controls.end()) continue;
        const DeviceControl* known = own.find(button->input);
        if (!known) own.controls.push_back(*button);
        const std::string name = known ? known->name : button->name;
        if (own.assignments.count(name) == 0) own.assignments[name] = a;
    }
    return own;
}

std::optional<ControlMap> parseControlMap(const std::string& jsonText, std::string& problem) {
    const json j = json::parse(jsonText, nullptr, false);
    if (!j.is_object()) {
        problem = "it isn't valid JSON";
        return std::nullopt;
    }
    ControlMap m;
    m.name = text(j, "name");
    if (m.name.empty()) {
        problem = "it has no \"name\"";
        return std::nullopt;
    }
    if (const auto it = j.find("ports"); it != j.end() && it->is_array())
        for (const json& p : *it)
            if (p.is_string()) m.ports.push_back(p.get<std::string>());
    if (m.ports.empty()) {
        problem = "it has no \"ports\", so it fits no device";
        return std::nullopt;
    }
    if (const auto it = j.find("start"); it != j.end() && it->is_array())
        for (const json& s : *it) {
            std::vector<uint8_t> message = s.is_string() ? parseSysEx(s.get<std::string>()) : std::vector<uint8_t>{};
            if (!message.empty()) m.start.push_back(std::move(message));
        }
    m.playsNotes = flag(j, "plays_notes", false);
    m.pickup = flag(j, "pickup", true);
    m.banks = flag(j, "banks", false);
    if (const auto it = j.find("colors"); it != j.end() && it->is_object())
        for (const auto& [name, value] : it->items())
            if (value.is_number()) m.colors[name] = whole(*it, name.c_str(), 0, 0, 127);
    if (const auto it = j.find("lights"); it != j.end() && it->is_object())
        for (const auto& [name, style] : it->items()) m.lights[name] = parseStyle(style);
    if (const auto it = j.find("controls"); it != j.end() && it->is_array())
        for (const json& c : *it) {
            if (!c.is_object() || text(c, "name").empty()) continue;
            const bool note = c.contains("note");
            if (!note && !c.contains("control")) continue;
            const ControlInput input{note ? ControlInput::Kind::Note : ControlInput::Kind::Control,
                                     whole(c, "channel", 1, 1, 16), whole(c, note ? "note" : "control", 0, 0, 127)};
            if (!m.find(input)) m.controls.push_back({text(c, "name"), input, text(c, "light")});
        }
    if (const auto it = j.find("map"); it != j.end() && it->is_object())
        for (const auto& [control, what] : it->items()) {
            if (what.is_string()) m.assignments[control] = {what.get<std::string>(), {}};
            else if (what.is_object()) m.assignments[control] = {text(what, "target"), text(what, "color")};
        }
    return m;
}

std::string dumpControlMap(const ControlMap& m) {
    json j;
    j["name"] = m.name;
    j["ports"] = m.ports;
    for (const auto& message : m.start) j["start"].push_back(dumpSysEx(message));
    j["plays_notes"] = m.playsNotes;
    j["pickup"] = m.pickup;
    if (m.banks) j["banks"] = true;
    if (!m.colors.empty()) j["colors"] = m.colors;
    for (const auto& [name, style] : m.lights) j["lights"][name] = dumpStyle(style);
    j["map"] = json::object();
    for (const DeviceControl& c : m.controls) {
        const auto it = m.assignments.find(c.name);
        if (it == m.assignments.end()) continue;
        if (it->second.color.empty()) j["map"][c.name] = it->second.target;
        else j["map"][c.name] = {{"target", it->second.target}, {"color", it->second.color}};
    }
    j["controls"] = json::array();
    for (const DeviceControl& c : m.controls) {
        json one = {{"name", c.name}, {c.input.kind == ControlInput::Kind::Note ? "note" : "control", c.input.number}};
        if (c.input.channel != 1) one["channel"] = c.input.channel;
        if (!c.light.empty()) one["light"] = c.light;
        j["controls"].push_back(one);
    }
    return j.dump(1, ' ', false, json::error_handler_t::replace) + "\n";
}

MapStore::MapStore(fs::path factoryDir, fs::path userDir) : factoryDir_(std::move(factoryDir)), userDir_(std::move(userDir)) {
    scan();
}

void MapStore::scan() {
    std::map<std::string, Entry> found;
    problems_.clear();
    for (const bool own : {false, true}) {
        std::error_code ec;
        for (fs::directory_iterator it(own ? userDir_ : factoryDir_, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->path().extension() != ".json") continue;
            std::string problem = "it can't be read";
            const auto content = readTextFile(it->path());
            const auto map = content ? parseControlMap(*content, problem) : std::nullopt;
            if (map) {
                const auto factory = own ? found.find(map->name) : found.end();
                found[map->name] = {factory != found.end() && !factory->second.own ? withBanks(*map, factory->second.map) : *map, own, it->path()};
            }
            else problems_.push_back(it->path().filename().string() + ": " + problem + ".");
        }
    }
    maps_.clear();
    for (auto& [name, entry] : found) maps_.push_back(std::move(entry));
}

const MapStore::Entry* MapStore::find(const std::string& name) const {
    const auto it = std::find_if(maps_.begin(), maps_.end(), [&](const Entry& e) { return e.map.name == name; });
    return it == maps_.end() ? nullptr : &*it;
}

const MapStore::Entry* MapStore::forPort(const std::string& port) const {
    const Entry* found = nullptr;
    for (const Entry& e : maps_)
        if (e.map.fits(port) && (!found || (e.own && !found->own))) found = &e;
    return found;
}

bool MapStore::save(const ControlMap& map) {
    const Entry* old = find(map.name);
    const fs::path path = old && old->own ? old->path : userDir_ / (fileName(map.name) + ".json");
    const bool ok = writeTextFile(path, dumpControlMap(map));
    scan();
    return ok;
}

bool MapStore::remove(const std::string& name) {
    const Entry* e = find(name);
    if (!e || !e->own) return false;
    std::error_code ec;
    fs::remove(e->path, ec);
    scan();
    return !ec;
}

}  // namespace synth
