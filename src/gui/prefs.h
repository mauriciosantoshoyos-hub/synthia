// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/final_mixer.h"
#include "tape/record_format.h"

#include <array>
#include <filesystem>
#include <map>
#include <string>

namespace synth {

/// @brief What the app remembers between launches. A value type: change a copy, then save it.
struct UiPrefs {
    static constexpr int kFontMin = 8;
    static constexpr int kFontMax = 32;
    static constexpr int kFontDefault = 16;

    int fontSize = kFontDefault;
    bool dark = true;
    int windowWidth = 1500;
    int windowHeight = 960;
    bool showKeyboard = true;
    bool tallMixer = true;    // upright faders, if the window has room for them
    bool foldTracks = false;  // only the selected track is shown in full
    bool showTracks = true;   // the tracks
    bool showSong = true;
    bool showNotes = true;    // arpeggiator and sequencer section
    bool showSound = true;    // signal flow section
    bool showEffects = true;  // effect controls section
    bool showVisualizer = true;
    std::string audioDevice;  // empty = system default
    int sampleRate = 48000;
    int bufferSize = 256;
    std::string midiDevice;   // empty = all devices
    std::string micDevice;    // empty = system default
    int micChannel = 0;       // which input of the device, from 0
    int micDelayMs = -1;      // how much later a singer arrives than they heard the music; -1 = guess
    std::map<std::string, std::string> controllerMaps;  // see MapChoices
    RecordFormat mixRecording{true, false, 24, {}};
    std::array<TrackRecording, kMaxTracks> trackRecording{};  // by track
    bool exportSound = true;  // whether projects and exported tracks get sound files, and with how many bits
    int exportBits = 32;     // tracks can be louder than other files can hold
    std::string exportFolder;  // where they go; empty for the usual place

    bool operator==(const UiPrefs&) const = default;
};

/// @brief Return `p` with every field inside its allowed range.
UiPrefs sanitizePrefs(UiPrefs p);
/// @brief Return `p` with the font `delta` points larger, within the limits.
UiPrefs withFontChange(UiPrefs p, int delta);

/// @brief Return `mine` with what belongs to a project's music taken from `saved`: how to record, and the choice of
/// controller maps. What belongs to the computer or to the user's taste stays, such as the sound card, folders,
/// the window and the text size.
UiPrefs withProjectSettings(UiPrefs mine, const UiPrefs& saved);

/// @brief Read preferences from JSON. Missing or invalid fields get their default.
UiPrefs parseUiPrefs(const std::string& jsonText);
std::string dumpUiPrefs(const UiPrefs& prefs);

std::filesystem::path uiPrefsPath();
UiPrefs loadUiPrefs();
bool saveUiPrefs(const UiPrefs& prefs);

}  // namespace synth
