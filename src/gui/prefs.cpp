// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/prefs.h"

#include "core/files.h"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <cctype>

namespace synth {
namespace {
using json = nlohmann::json;

int readInt(const json& j, const char* key, int fallback) {
    const auto it = j.find(key);
    if (it == j.end() || !it->is_number()) return fallback;
    return static_cast<int>(std::clamp(it->get<double>(), -1.0e6, 1.0e6));
}
bool readBool(const json& j, const char* key, bool fallback) {
    const auto it = j.find(key);
    return it != j.end() && it->is_boolean() ? it->get<bool>() : fallback;
}
std::string readText(const json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string{};
}
std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}
}  // namespace

UiPrefs sanitizePrefs(UiPrefs p) {
    p.fontSize = std::clamp(p.fontSize, UiPrefs::kFontMin, UiPrefs::kFontMax);
    p.windowWidth = std::clamp(p.windowWidth, 480, 16384);
    p.windowHeight = std::clamp(p.windowHeight, 360, 16384);
    if (p.sampleRate != 44100 && p.sampleRate != 48000) p.sampleRate = 48000;
    int buffer = 64;
    while (buffer < p.bufferSize && buffer < 1024) buffer *= 2;
    p.bufferSize = buffer;
    return p;
}

UiPrefs withFontChange(UiPrefs p, int delta) {
    p.fontSize += delta;
    return sanitizePrefs(std::move(p));
}

UiPrefs parseUiPrefs(const std::string& jsonText) {
    const json j = json::parse(jsonText, nullptr, false);
    if (!j.is_object()) return {};
    const UiPrefs d;
    UiPrefs p;
    p.fontSize = readInt(j, "font_size", d.fontSize);
    p.dark = lower(readText(j, "theme")) != "light";
    p.windowWidth = readInt(j, "window_width", d.windowWidth);
    p.windowHeight = readInt(j, "window_height", d.windowHeight);
    p.showKeyboard = readBool(j, "show_keyboard", d.showKeyboard);
    p.tallMixer = readBool(j, "tall_mixer", d.tallMixer);
    p.showVoices = readBool(j, "show_voices", d.showVoices);
    p.showNotes = readBool(j, "show_notes", d.showNotes);
    p.showSound = readBool(j, "show_sound", d.showSound);
    p.showEffects = readBool(j, "show_effects", d.showEffects);
    p.audioDevice = readText(j, "audio_device");
    p.sampleRate = readInt(j, "sample_rate", d.sampleRate);
    p.bufferSize = readInt(j, "buffer_size", d.bufferSize);
    p.midiDevice = readText(j, "midi_device");
    if (const auto it = j.find("controller_maps"); it != j.end() && it->is_object())
        for (const auto& [device, map] : it->items())
            if (map.is_string()) p.controllerMaps[device] = map.get<std::string>();
    return sanitizePrefs(std::move(p));
}

std::string dumpUiPrefs(const UiPrefs& prefs) {
    const UiPrefs p = sanitizePrefs(prefs);
    const json j = {{"version", 2},
                    {"font_size", p.fontSize},
                    {"theme", p.dark ? "dark" : "light"},
                    {"window_width", p.windowWidth},
                    {"window_height", p.windowHeight},
                    {"show_keyboard", p.showKeyboard},
                    {"tall_mixer", p.tallMixer},
                    {"show_voices", p.showVoices},
                    {"show_notes", p.showNotes},
                    {"show_sound", p.showSound},
                    {"show_effects", p.showEffects},
                    {"audio_device", p.audioDevice},
                    {"sample_rate", p.sampleRate},
                    {"buffer_size", p.bufferSize},
                    {"midi_device", p.midiDevice},
                    {"controller_maps", p.controllerMaps}};
    return j.dump(2, ' ', false, json::error_handler_t::replace);
}

std::filesystem::path uiPrefsPath() { return configDir() / "ui.json"; }

UiPrefs loadUiPrefs() {
    const auto text = readTextFile(uiPrefsPath());
    return text ? parseUiPrefs(*text) : UiPrefs{};
}

bool saveUiPrefs(const UiPrefs& prefs) { return writeTextFile(uiPrefsPath(), dumpUiPrefs(prefs)); }

}  // namespace synth
