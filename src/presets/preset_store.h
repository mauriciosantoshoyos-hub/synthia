// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/audio_engine.h"

#include <filesystem>
#include <string>
#include <vector>

namespace synth {

/// @brief Set every sound setting of every voice, the mixer, routing and tempo to its default.
void applyDefaults(AudioEngine& eng);

/// @brief Return all eight voices, the mixer, routing and tempo as JSON.
std::string dumpPreset(AudioEngine& eng, const std::string& name = {});

/// @brief Load a preset. Anything it leaves out gets its default, so no preset depends on the one before.
/// @return False, with the engine untouched, when `jsonText` isn't a preset.
bool applyPreset(AudioEngine& eng, const std::string& jsonText);

enum class PresetResult { Ok, BadName, NotFound, AlreadyExists, FactoryPreset, Unreadable, WriteFailed };

/// @brief Return a sentence that tells the user what went wrong, or an empty one for Ok.
const char* presetMessage(PresetResult r);

/// @brief Report whether `name` can be a preset's file name: not empty, too long, hidden or a path.
bool validPresetName(const std::string& name);

/// @brief The presets on disk: read-only ones that came with the program, and the user's own.
///
/// A user preset with the same name as a factory preset takes its place; deleting it brings the
/// factory one back.
class PresetStore {
public:
    PresetStore(std::filesystem::path factoryDir, std::filesystem::path userDir);

    void scan();
    const std::vector<std::string>& names() const { return names_; }
    const std::string& current() const { return current_; }
    /// Position of the current preset in names(), or 0.
    int index() const;
    /// True when `name` is one of the user's own files, which may be renamed and deleted.
    bool isUserPreset(const std::string& name) const;

    PresetResult load(AudioEngine& eng, const std::string& name);
    /// @brief Save to the user's folder.
    /// @param replace False refuses to overwrite one of the user's presets.
    PresetResult save(AudioEngine& eng, const std::string& name, bool replace);
    PresetResult rename(const std::string& from, const std::string& to);
    PresetResult remove(const std::string& name);
    /// @brief Load the preset `offset` places further on, wrapping around.
    PresetResult step(AudioEngine& eng, int offset);

    /// @brief Report whether the sound differs from the preset as it was loaded or saved.
    bool edited(AudioEngine& eng) const;
    /// Name of the preset whose unsaved changes were replaced by loading another one, or empty.
    const std::string& recoverable() const { return replaced_.name; }
    /// @brief Bring those changes back. Unsaved changes made since then trade places with them.
    void recover(AudioEngine& eng);

private:
    struct Snapshot {
        std::string name;
        std::string text;
    };
    std::filesystem::path userPath(const std::string& name) const;
    std::filesystem::path find(const std::string& name) const;
    std::filesystem::path factoryDir_, userDir_;
    std::vector<std::string> names_;
    std::string current_ = "Init";
    std::string clean_;    // the sound as loaded or saved; empty before the first load
    Snapshot replaced_{};
};

}  // namespace synth
