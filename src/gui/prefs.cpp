// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/prefs.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <system_error>

namespace synth {
namespace {

using json = nlohmann::json;

std::string lower(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

}  // namespace

void UiPrefs::clamp() noexcept {
    if (fontSize < kFontMin) fontSize = kFontMin;
    if (fontSize > kFontMax) fontSize = kFontMax;
}

bool UiPrefs::setFontSize(int size) noexcept {
    const int before = fontSize;
    fontSize = size;
    clamp();
    return fontSize != before;
}

bool UiPrefs::bumpFont(int delta) noexcept { return setFontSize(fontSize + delta); }

bool UiPrefs::resetFont() noexcept { return setFontSize(kFontDefault); }

std::filesystem::path configDir() {
    if (const char* e = std::getenv("SYNTH_CONFIG_DIR"); e && *e) return e;
    if (const char* x = std::getenv("XDG_CONFIG_HOME"); x && *x)
        return std::filesystem::path(x) / "synth";
    if (const char* h = std::getenv("HOME"); h && *h) return std::filesystem::path(h) / ".config" / "synth";
    return std::filesystem::temp_directory_path() / "synth";
}

std::filesystem::path uiPrefsPath() { return configDir() / "ui.json"; }

UiPrefs parseUiPrefs(const std::string& jsonText) {
    UiPrefs prefs;
    const json j = json::parse(jsonText, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return prefs;
    if (j.contains("font_size") && j["font_size"].is_number()) {
        prefs.fontSize = static_cast<int>(j["font_size"].get<double>());
    }
    if (j.contains("theme") && j["theme"].is_string()) {
        prefs.dark = lower(j["theme"].get<std::string>()) != "light";
    }
    prefs.clamp();
    return prefs;
}

std::string dumpUiPrefs(const UiPrefs& prefs) {
    UiPrefs p = prefs;
    p.clamp();
    json j;
    j["version"] = 1;
    j["theme"] = p.dark ? "dark" : "light";
    j["font_size"] = p.fontSize;
    return j.dump(2);
}

UiPrefs loadUiPrefsFrom(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) return {};
    std::ifstream in(path);
    if (!in) return {};
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return parseUiPrefs(text);
}

bool saveUiPrefsTo(const UiPrefs& prefs, const std::filesystem::path& path) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return false;
    const auto tmp = path.string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) return false;
        out << dumpUiPrefs(prefs);
        if (!out) return false;
    }
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

UiPrefs loadUiPrefs() { return loadUiPrefsFrom(uiPrefsPath()); }

bool saveUiPrefs(const UiPrefs& prefs) { return saveUiPrefsTo(prefs, uiPrefsPath()); }

}  // namespace synth
