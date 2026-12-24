// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace synth {

/// @brief Read a whole file, or return nothing if it can't be read.
std::optional<std::string> readTextFile(const std::filesystem::path& path);

/// @brief Replace `path` with `text`, creating its folder if needed.
///
/// The text goes to a temporary file first, so a crash or full disk never leaves half a file behind.
/// @return False when anything failed. The old file is then still there.
bool writeTextFile(const std::filesystem::path& path, const std::string& text);

/// @brief Return the folder for settings: $SYNTH_CONFIG_DIR, $XDG_CONFIG_HOME/synth or ~/.config/synth.
std::filesystem::path configDir();

/// @brief Return the folder for the user's own presets: $XDG_DATA_HOME/synth/presets or
/// ~/.local/share/synth/presets.
std::filesystem::path userPresetDir();

/// @brief Return the folder with the presets that came with the program, or an empty path.
///
/// Looks at $SYNTH_PRESET_DIR, then ../share/synth/presets next to the program (how it is installed),
/// then in a presets folder one or two levels up (running from a build folder).
std::filesystem::path factoryPresetDir();
/// @brief Controller maps: the user's own, and the ones that came with the program.
std::filesystem::path userMapDir();
std::filesystem::path factoryMapDir();

/// @brief Return the user's home folder.
std::filesystem::path homeDir();
/// @brief Return where recordings go unless the user chose something else: Synthia in the music folder.
std::filesystem::path userRecordingDir();

}  // namespace synth
