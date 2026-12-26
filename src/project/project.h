// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "presets/preset_store.h"
#include "project/bounce.h"

#include <atomic>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace synth {

// A project is a folder with everything about one piece of music (spec: Projects). project.json alone brings the
// music back. A track export is the same for one track.

/// Files by their name, such as presets and controller maps.
using NamedTexts = std::map<std::string, std::string>;

/// @brief The music of a project: what project.json holds.
struct Project {
    std::string name;
    std::string setup;     // from dumpSetup(), with the names of the presets
    int selected = 0;      // the track that was shown
    NamedTexts presets{};  // the user's own ones that the tracks play
};
std::string dumpProject(const Project& p);
/// @brief Read project.json. Returns nothing if it isn't one.
std::optional<Project> parseProject(const std::string& jsonText);

/// @brief What the JSON file of an exported track holds.
struct TrackFile {
    std::string track;     // from dumpWholeTrack()
    NamedTexts presets{};  // the user's own preset that it plays
};
std::string dumpTrackFile(const TrackFile& t);
std::optional<TrackFile> parseTrackFile(const std::string& jsonText);

/// @brief Collect the current music into a project.
Project currentProject(AudioEngine& eng, const PresetStore& presets, const std::string& name);
/// @brief Collect one track.
TrackFile currentTrack(AudioEngine& eng, const PresetStore& presets, int track);

/// @brief Replace the music with a project. PresetStore::restoreTracks() undoes it, except that presets which
/// were added stay.
/// @return False, with nothing changed, if the project's setup can't be used.
bool openProject(AudioEngine& eng, PresetStore& presets, const Project& p, const Takes& takes = {});
/// @brief Add an exported track behind the others. Returns false if all eight are in use or it can't be used.
bool openTrack(AudioEngine& eng, PresetStore& presets, const TrackFile& t, const Takes& takes = {});
/// @brief Read the takes that go with a project's folder, or with the file of an exported track.
/// @param text What names them: Project::setup or TrackFile::track.
Takes readTakes(const std::filesystem::path& projectOrTrackFile, const std::string& text);

/// @brief Read all settings and maps that a project's folder has besides project.json.
struct ProjectExtras {
    std::optional<std::string> settings;
    std::vector<std::string> maps;
};
ProjectExtras readExtras(const std::filesystem::path& folder);
/// @brief Read project.json in a project's folder.
std::optional<Project> readProject(const std::filesystem::path& folder);

/// @brief Return the folder of a project: `path` itself, or the one that the file `path` is in, or nothing.
std::optional<std::filesystem::path> projectFolder(const std::filesystem::path& path);
/// @brief Return the JSON file of an exported track: `path` itself, or the one in the folder `path`, or nothing.
std::optional<std::filesystem::path> trackFile(const std::filesystem::path& path);

/// @brief One line in a list of projects or exported tracks.
struct ExportEntry {
    std::string name;  // of the folder
    std::filesystem::path path;
};
/// @brief List the projects in a folder, newest first.
std::vector<ExportEntry> listProjects(const std::filesystem::path& folder);
std::vector<ExportEntry> listTracks(const std::filesystem::path& folder);

/// @brief Return a new folder in `parent`, named after the time and `name`. It isn't created.
/// @param seconds Since 1970.
std::filesystem::path newExportFolder(const std::filesystem::path& parent, int64_t seconds, const std::string& name);

/// @brief The MIDI and sound files that belong to an export, and the music they are made from.
struct ExportPlan {
    std::filesystem::path folder;
    std::string setup;  // from dumpSetup()
    Takes takes{};      // that it names
    float sampleRate = 48000.f;
    std::vector<BouncePass> passes;  // see bouncePasses()
    BounceFiles files;
};
/// @brief Plan the files of a project: one of each kind per track, and the full mix.
/// @param sound False for MIDI files alone.
ExportPlan planProject(AudioEngine& eng, const PresetStore& presets, const std::filesystem::path& folder, bool sound, int bits);
/// @brief Plan the files of one track. They are named after the folder.
ExportPlan planTrack(AudioEngine& eng, const PresetStore& presets, int track, const std::filesystem::path& folder, bool sound, int bits);

/// @brief Write everything of a project that is needed to open it again: the texts, and the takes from the microphone.
/// @param plan     Says where, from planProject().
/// @param settings The program's settings, as JSON.
/// @param maps     Controller maps, as JSON.
/// @return False when a file can't be written.
bool writeProject(AudioEngine& eng, const PresetStore& presets, const std::string& name, const ExportPlan& plan, const std::string& settings,
                  const NamedTexts& maps);
/// @brief Write the JSON file of an exported track, and its takes.
bool writeTrack(AudioEngine& eng, const PresetStore& presets, int track, const ExportPlan& plan);

/// @brief Writes the MIDI and sound files of an export in the background, while the user goes on playing.
class ExportJob {
public:
    explicit ExportJob(ExportPlan plan);
    /// Stops the work if it isn't done. What is finished stays.
    ~ExportJob();
    ExportJob(const ExportJob&) = delete;
    ExportJob& operator=(const ExportJob&) = delete;

    const std::filesystem::path& folder() const { return plan_.folder; }
    float progress() const { return progress_; }
    void cancel() { cancel_ = true; }
    /// @brief Return how it ended, or nothing while it goes on.
    std::optional<BounceReport> result() const { return done_.load(std::memory_order_acquire) ? std::optional(result_) : std::nullopt; }

private:
    const ExportPlan plan_;
    std::atomic<float> progress_{0.f};
    std::atomic<bool> cancel_{false};
    std::atomic<bool> done_{false};
    BounceReport result_;
    std::thread thread_;
};

}  // namespace synth
