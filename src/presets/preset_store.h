// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/audio_engine.h"

#include <filesystem>
#include <string>
#include <vector>

namespace synth {

std::string dumpPreset(AudioEngine& eng, const std::string& name = {});
bool applyPreset(AudioEngine& eng, const std::string& jsonText);
bool savePresetFile(AudioEngine& eng, const std::filesystem::path& path, const std::string& name);
bool loadPresetFile(AudioEngine& eng, const std::filesystem::path& path);

class PresetStore {
public:
    void addSearchPath(std::filesystem::path p);
    void scan();
    const std::vector<std::string>& names() const { return names_; }
    const std::string& current() const { return current_; }
    int index() const;
    bool load(AudioEngine& eng, const std::string& name);
    bool save(AudioEngine& eng, const std::string& name, const std::filesystem::path& dir);
    bool rename(const std::string& from, const std::string& to);
    bool remove(const std::string& name);
    void init(AudioEngine& eng);
    bool next(AudioEngine& eng);
    bool prev(AudioEngine& eng);

private:
    std::filesystem::path find(const std::string& name) const;
    std::vector<std::filesystem::path> paths_;
    std::vector<std::string> names_;
    std::string current_ = "Init";
};

}  // namespace synth
