// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/files.h"

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>

namespace synth {
namespace fs = std::filesystem;
namespace {

std::optional<fs::path> envPath(const char* name) {
    const char* v = std::getenv(name);
    if (!v || !*v) return std::nullopt;
    return fs::path(v);
}

fs::path xdgDir(const char* variable, const char* underHome) {
    if (const auto x = envPath(variable)) return *x / "synth";
    if (const auto h = envPath("HOME")) return *h / underHome / "synth";
    std::error_code ec;
    return fs::temp_directory_path(ec) / "synth";
}

}  // namespace

std::optional<std::string> readTextFile(const fs::path& path) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) return std::nullopt;
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) return std::nullopt;
    return text;
}

bool writeTextFile(const fs::path& path, const std::string& text) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    if (ec) return false;
    const fs::path tmp = path.string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << text;
        out.close();
        if (!out) {
            fs::remove(tmp, ec);
            return false;
        }
    }
    fs::rename(tmp, path, ec);
    if (!ec) return true;
    std::error_code ignored;
    fs::remove(tmp, ignored);
    return false;
}

fs::path configDir() {
    if (const auto e = envPath("SYNTH_CONFIG_DIR")) return *e;
    return xdgDir("XDG_CONFIG_HOME", ".config");
}

fs::path userPresetDir() { return xdgDir("XDG_DATA_HOME", ".local/share") / "presets"; }

fs::path factoryPresetDir() {
    if (const auto e = envPath("SYNTH_PRESET_DIR")) return *e;
    std::error_code ec;
    const fs::path bin = fs::read_symlink("/proc/self/exe", ec).parent_path();
    if (ec) return {};
    for (const fs::path& dir :
         {bin.parent_path() / "share/synth/presets", bin.parent_path() / "presets", bin / "presets"}) {
        if (fs::is_directory(dir, ec)) return dir;
    }
    return {};
}

fs::path homeDir() {
    std::error_code ec;
    return envPath("HOME").value_or(fs::temp_directory_path(ec));
}

fs::path userRecordingDir() { return envPath("XDG_MUSIC_DIR").value_or(homeDir() / "Music") / "Synthia"; }

fs::path userMapDir() { return userPresetDir().parent_path() / "maps"; }
// Both folders are installed side by side, and lie side by side in the source.
fs::path factoryMapDir() {
    const fs::path presets = factoryPresetDir();
    return presets.empty() ? presets : (presets / "").parent_path().parent_path() / "maps";
}

}  // namespace synth
