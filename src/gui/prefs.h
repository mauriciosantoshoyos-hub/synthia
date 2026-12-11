// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>
#include <string>

namespace synth {

struct UiPrefs {
    static constexpr int kFontMin = 8;
    static constexpr int kFontMax = 32;
    static constexpr int kFontDefault = 16;

    int fontSize = kFontDefault;
    bool dark = true;

    void clamp() noexcept;
    bool setFontSize(int size) noexcept;
    bool bumpFont(int delta) noexcept;
    bool resetFont() noexcept;
};

std::filesystem::path configDir();
std::filesystem::path uiPrefsPath();
UiPrefs parseUiPrefs(const std::string& jsonText);
std::string dumpUiPrefs(const UiPrefs& prefs);
UiPrefs loadUiPrefsFrom(const std::filesystem::path& path);
bool saveUiPrefsTo(const UiPrefs& prefs, const std::filesystem::path& path);
UiPrefs loadUiPrefs();
bool saveUiPrefs(const UiPrefs& prefs);

}  // namespace synth
