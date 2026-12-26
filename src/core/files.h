// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>

namespace synth {

/// @brief Report whether this system can store a file with that name. Windows refuses some letters and words.
bool storableName(const std::string& name);

/// @brief Read a whole file, or return nothing if it can't be read.
std::optional<std::string> readTextFile(const std::filesystem::path& path);

/// @brief Replace `path` with `text`, creating its folder if needed.
///
/// The text goes to a temporary file first, so a crash or full disk never leaves half a file behind.
/// @return False when anything failed. The old file is then still there.
bool writeTextFile(const std::filesystem::path& path, const std::string& text);

/// @brief Open a file as std::fopen() does, whatever letters its path has. It can be renamed and deleted meanwhile.
/// @param mode "rb", "wb", or "wbx" for a file that must not exist yet.
std::FILE* openFile(const std::filesystem::path& path, const char* mode);
/// @brief Go to a place in a file, also behind the first 2 GB.
bool seekFile(std::FILE* file, int64_t position);
int64_t tellFile(std::FILE* file);

#ifdef _WIN32
/// @brief Turn a text from Windows into UTF-8, which is what the program uses inside.
std::string narrow(const wchar_t* text);
#endif

// On Windows, a folder named "portable" next to the program holds settings, presets and maps. Then the whole
// program is one folder that can be moved or copied. Without it they are in %APPDATA%/Synthia.
// On macOS they are in ~/Library/Application Support/Synthia. On both systems, the variables below still win.

/// @brief Return the folder for settings: $SYNTH_CONFIG_DIR, $XDG_CONFIG_HOME/synth or ~/.config/synth.
std::filesystem::path configDir();

/// @brief Return the folder for the user's own presets: $XDG_DATA_HOME/synth/presets or
/// ~/.local/share/synth/presets.
std::filesystem::path userPresetDir();

/// @brief Return the folder with the presets that came with the program, or an empty path.
///
/// Looks at $SYNTH_PRESET_DIR, then ../share/synth/presets next to the program (how it is installed),
/// then in ../Resources/presets (inside Synthia.app), then in a presets folder one or two levels up (running from a
/// build folder).
std::filesystem::path factoryPresetDir();
/// @brief Controller maps: the user's own, and the ones that came with the program.
std::filesystem::path userMapDir();
std::filesystem::path factoryMapDir();

/// @brief Write a path as an address that begins with file://, for systems that open nothing else.
std::string fileUrl(const std::filesystem::path& path);

/// @brief Return the user's home folder.
std::filesystem::path homeDir();
/// @brief Return where recordings go unless the user chose something else: Synthia in the music folder.
std::filesystem::path userRecordingDir();

}  // namespace synth
