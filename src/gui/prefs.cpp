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
RecordFormat readFormat(const json& j) {
    RecordFormat f;
    if (!j.is_object()) return f;
    f.wav = readBool(j, "wav", f.wav);
    f.midi = readBool(j, "midi", f.midi);
    f.bits = readInt(j, "bits", f.bits);
    f.folder = readText(j, "folder");
    return sanitized(f);
}
json dumpFormat(const RecordFormat& f) { return {{"wav", f.wav}, {"midi", f.midi}, {"bits", f.bits}, {"folder", f.folder}}; }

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
    p.micChannel = std::clamp(p.micChannel, 0, 7);
    p.micDelayMs = p.micDelayMs < 0 ? -1 : std::min(p.micDelayMs, 700);
    if (p.exportBits != 16 && p.exportBits != 24) p.exportBits = 32;
    p.mixRecording = sanitized(p.mixRecording);
    p.mixRecording.wav = true;
    p.mixRecording.midi = false;
    for (TrackRecording& v : p.trackRecording) {
        v.file = sanitized(v.file);
        v.loop = v.loop || (!v.file.wav && !v.file.midi);  // Rec always records into something
    }
    return p;
}

UiPrefs withFontChange(UiPrefs p, int delta) {
    p.fontSize += delta;
    return sanitizePrefs(std::move(p));
}

UiPrefs withProjectSettings(UiPrefs mine, const UiPrefs& saved) {
    mine.mixRecording.bits = saved.mixRecording.bits;
    for (std::size_t v = 0; v < mine.trackRecording.size(); ++v) {
        const std::string folder = mine.trackRecording[v].file.folder;
        mine.trackRecording[v] = saved.trackRecording[v];
        mine.trackRecording[v].file.folder = folder;
    }
    for (const auto& [device, map] : saved.controllerMaps) mine.controllerMaps[device] = map;
    return sanitizePrefs(std::move(mine));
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
    p.foldTracks = readBool(j, "fold_tracks", d.foldTracks);
    p.showTracks = readBool(j, "show_voices", d.showTracks);
    p.showSong = readBool(j, "show_song", d.showSong);
    p.showNotes = readBool(j, "show_notes", d.showNotes);
    p.showSound = readBool(j, "show_sound", d.showSound);
    p.showEffects = readBool(j, "show_effects", d.showEffects);
    p.showVisualizer = readBool(j, "show_visualizer", d.showVisualizer);
    p.audioDevice = readText(j, "audio_device");
    p.sampleRate = readInt(j, "sample_rate", d.sampleRate);
    p.bufferSize = readInt(j, "buffer_size", d.bufferSize);
    p.midiDevice = readText(j, "midi_device");
    p.micDevice = readText(j, "mic_device");
    p.micChannel = readInt(j, "mic_channel", d.micChannel);
    p.micDelayMs = readInt(j, "mic_delay_ms", d.micDelayMs);
    if (const auto it = j.find("record_mix"); it != j.end()) p.mixRecording = readFormat(*it);
    if (const auto it = j.find("record_voices"); it != j.end() && it->is_array())
        for (std::size_t v = 0; v < std::min(p.trackRecording.size(), it->size()); ++v) {
            const json& one = (*it)[v];
            if (one.is_object()) p.trackRecording[v] = {readBool(one, "loop", true), readFormat(one)};
        }
    p.exportSound = readBool(j, "export_sound", d.exportSound);
    p.exportBits = readInt(j, "export_bits", d.exportBits);
    p.exportFolder = readText(j, "export_folder");
    if (const auto it = j.find("controller_maps"); it != j.end() && it->is_object())
        for (const auto& [device, map] : it->items())
            if (map.is_string()) p.controllerMaps[device] = map.get<std::string>();
    return sanitizePrefs(std::move(p));
}

std::string dumpUiPrefs(const UiPrefs& prefs) {
    const UiPrefs p = sanitizePrefs(prefs);
    json tracks = json::array();
    for (const TrackRecording& v : p.trackRecording) {
        tracks.push_back(dumpFormat(v.file));
        tracks.back()["loop"] = v.loop;
    }
    const json j = {{"version", 2},
                    {"font_size", p.fontSize},
                    {"theme", p.dark ? "dark" : "light"},
                    {"window_width", p.windowWidth},
                    {"window_height", p.windowHeight},
                    {"show_keyboard", p.showKeyboard},
                    {"tall_mixer", p.tallMixer},
                    {"fold_tracks", p.foldTracks},
                    {"show_voices", p.showTracks},
                    {"show_song", p.showSong},
                    {"show_notes", p.showNotes},
                    {"show_sound", p.showSound},
                    {"show_effects", p.showEffects},
                    {"show_visualizer", p.showVisualizer},
                    {"audio_device", p.audioDevice},
                    {"sample_rate", p.sampleRate},
                    {"buffer_size", p.bufferSize},
                    {"midi_device", p.midiDevice},
                    {"mic_device", p.micDevice},
                    {"mic_channel", p.micChannel},
                    {"mic_delay_ms", p.micDelayMs},
                    {"controller_maps", p.controllerMaps},
                    {"record_mix", dumpFormat(p.mixRecording)},
                    {"record_voices", tracks},
                    {"export_sound", p.exportSound},
                    {"export_bits", p.exportBits},
                    {"export_folder", p.exportFolder}};
    return j.dump(2, ' ', false, json::error_handler_t::replace);
}

std::filesystem::path uiPrefsPath() { return configDir() / "ui.json"; }

UiPrefs loadUiPrefs() {
    const auto text = readTextFile(uiPrefsPath());
    return text ? parseUiPrefs(*text) : UiPrefs{};
}

bool saveUiPrefs(const UiPrefs& prefs) { return writeTextFile(uiPrefsPath(), dumpUiPrefs(prefs)); }

}  // namespace synth
