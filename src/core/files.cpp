// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/files.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <knownfolders.h>
#include <shlobj.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace synth {
namespace fs = std::filesystem;
namespace {

std::optional<fs::path> envPath(const char* name) {
#ifdef _WIN32
    const wchar_t* v = _wgetenv(fs::path(name).c_str());
#else
    const char* v = std::getenv(name);
#endif
    if (!v || !*v) return std::nullopt;
    return fs::path(v);
}

/// The folder that the program is in, or an empty path.
fs::path programDir() {
#ifdef _WIN32
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return fs::path(path).parent_path();
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);  // says how long the path is
    std::string path(size, '\0');
    if (_NSGetExecutablePath(path.data(), &size) != 0) return {};
    std::error_code ec;
    return fs::canonical(path.c_str(), ec).parent_path();
#else
    std::error_code ec;
    return fs::read_symlink("/proc/self/exe", ec).parent_path();
#endif
}

#ifdef _WIN32
std::optional<fs::path> knownFolder(const KNOWNFOLDERID& id) {
    wchar_t* path = nullptr;
    const bool ok = SHGetKnownFolderPath(id, 0, nullptr, &path) == S_OK;
    const auto out = ok ? std::optional(fs::path(path)) : std::nullopt;
    CoTaskMemFree(path);
    return out;
}

/// Where everything of the user goes, unless a variable says otherwise.
fs::path ownDir() {
    std::error_code ec;
    if (const fs::path portable = programDir() / "portable"; fs::is_directory(portable, ec)) return portable;
    return knownFolder(FOLDERID_RoamingAppData).value_or(fs::temp_directory_path(ec)) / "Synthia";
}
#elif defined(__APPLE__)
/// Where everything of the user goes, unless a variable says otherwise.
fs::path ownDir() { return homeDir() / "Library" / "Application Support" / "Synthia"; }
#endif

fs::path xdgDir(const char* variable, [[maybe_unused]] const char* underHome) {
    if (const auto x = envPath(variable)) return *x / "synth";
#if defined(_WIN32) || defined(__APPLE__)
    return ownDir();
#else
    if (const auto h = envPath("HOME")) return *h / underHome / "synth";
    std::error_code ec;
    return fs::temp_directory_path(ec) / "synth";
#endif
}

}  // namespace

#ifdef _WIN32
bool storableName(const std::string& name) {
    if (name.empty() || name.back() == '.' || name.back() == ' ' || name.find_first_of("<>:\"/\\|?*") != std::string::npos) return false;
    // Since the days of DOS these are devices, whatever comes behind a dot. A preset with such a name would vanish.
    std::string word = name.substr(0, name.find('.'));
    std::transform(word.begin(), word.end(), word.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    const bool numbered = word.size() == 4 && (word.starts_with("COM") || word.starts_with("LPT")) && word[3] >= '1' && word[3] <= '9';
    return !numbered && word != "CON" && word != "PRN" && word != "AUX" && word != "NUL";
}
#else
bool storableName(const std::string&) { return true; }
#endif

#ifdef _WIN32
std::string narrow(const wchar_t* text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string out(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
    out.pop_back();  // the zero at the end
    return out;
}

// Windows' own fopen() locks a file, so that a recording couldn't be renamed or deleted while it can be played.
std::FILE* openFile(const fs::path& path, const char* mode) {
    const std::string how = mode;
    const bool reads = how.starts_with('r'), isNew = how.ends_with('x');
    const DWORD create = reads ? OPEN_EXISTING : isNew ? CREATE_NEW : CREATE_ALWAYS;
    const HANDLE handle = CreateFileW(path.c_str(), reads ? GENERIC_READ : GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, create, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return nullptr;
    const int number = _open_osfhandle(reinterpret_cast<intptr_t>(handle), _O_BINARY | (reads ? _O_RDONLY : 0));
    if (number < 0) {
        CloseHandle(handle);
        return nullptr;
    }
    std::FILE* const file = _fdopen(number, reads ? "rb" : "wb");
    if (!file) _close(number);
    return file;
}
bool seekFile(std::FILE* file, int64_t position) { return _fseeki64(file, position, SEEK_SET) == 0; }
int64_t tellFile(std::FILE* file) { return _ftelli64(file); }
#else
std::FILE* openFile(const fs::path& path, const char* mode) { return std::fopen(path.c_str(), mode); }
bool seekFile(std::FILE* file, int64_t position) { return fseeko(file, static_cast<off_t>(position), SEEK_SET) == 0; }
int64_t tellFile(std::FILE* file) { return ftello(file); }
#endif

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
    const fs::path tmp = fs::path(path).concat(".tmp");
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
    const fs::path bin = programDir();
    if (bin.empty()) return {};
    for (const fs::path& dir :
         {bin.parent_path() / "share/synth/presets", bin.parent_path() / "Resources/presets", bin.parent_path() / "presets", bin / "presets"}) {
        if (fs::is_directory(dir, ec)) return dir;
    }
    return {};
}

std::string fileUrl(const fs::path& path) {
    constexpr const char* kHex = "0123456789ABCDEF";
    std::string out = "file://";
    for (const char c : path.generic_string()) {
        const auto byte = static_cast<unsigned char>(c);
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || std::string_view("/-._~").find(c) != std::string_view::npos;
        out += plain ? std::string(1, c) : std::string{'%', kHex[byte >> 4], kHex[byte & 15]};
    }
    return out;
}

fs::path homeDir() {
    std::error_code ec;
#ifdef _WIN32
    return knownFolder(FOLDERID_Profile).value_or(fs::temp_directory_path(ec));
#else
    return envPath("HOME").value_or(fs::temp_directory_path(ec));
#endif
}

fs::path userRecordingDir() {
    if (const auto e = envPath("XDG_MUSIC_DIR")) return *e / "Synthia";
#ifdef _WIN32
    if (const auto music = knownFolder(FOLDERID_Music)) return *music / "Synthia";  // people move it, to OneDrive for example
#endif
    return homeDir() / "Music" / "Synthia";
}

fs::path userMapDir() { return userPresetDir().parent_path() / "maps"; }
// Both folders are installed side by side, and lie side by side in the source.
fs::path factoryMapDir() {
    const fs::path presets = factoryPresetDir();
    return presets.empty() ? presets : (presets / "").parent_path().parent_path() / "maps";
}

}  // namespace synth
