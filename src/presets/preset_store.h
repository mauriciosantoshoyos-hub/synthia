// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/audio_engine.h"
#include "mic/take_file.h"

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace synth {

/// The kinds of sound that presets are sorted into, in the order the panel lists them. The last one takes
/// presets that don't name a kind.
inline constexpr std::array<const char*, 10> kPresetCategories{"Bass",      "Leads", "Keys",    "Plucks", "Pads",
                                                               "Sequences", "Drums", "Effects", "Mic",    "Other"};
constexpr int kOtherCategory = static_cast<int>(kPresetCategories.size()) - 1;
/// Presets for mic tracks. They have no use for an oscillator, and other tracks have none for these.
constexpr int kMicCategory = kOtherCategory - 1;

using TrackNames = std::array<std::string, kMaxTracks>;

// A preset is the sound of one track. A setup is all eight tracks with the mixer, routing and tempo.

/// @brief Return one track as a preset file: its sound, effects, arpeggiator and sequencer.
/// @param category A position in kPresetCategories.
std::string dumpPreset(Track& track, const std::string& name = {}, int category = kOtherCategory);

/// @brief Load a preset into one track. Anything it leaves out gets its default, so no preset depends on the
/// one before.
/// @return False, with the track untouched, when `jsonText` isn't a preset.
bool applyPreset(Track& track, const std::string& jsonText);

/// @brief Set every sound setting of every track, the mixer, routing and tempo to its default.
void applyDefaults(AudioEngine& eng);

/// @brief Return all eight tracks, the mixer, routing and tempo as a setup file.
/// @param tracks The name of the preset that each track plays.
std::string dumpSetup(AudioEngine& eng, const std::string& name = {}, const TrackNames& tracks = {});

/// @brief Load a setup. Anything it leaves out gets its default.
/// @param takes The takes that it names, from collectTakes() or loadTakes(). Loops whose take isn't there are empty.
/// @return False, with the engine untouched, when `jsonText` isn't a setup.
bool applySetup(AudioEngine& eng, const std::string& jsonText, const Takes& takes = {});

/// @brief Return all takes that the tracks have now.
Takes collectTakes(AudioEngine& eng);
/// @brief List the takes that a setup, or a track from dumpWholeTrack(), names.
std::vector<TakeNote> takesIn(const std::string& jsonText);

/// @brief Return everything about one track as JSON: its sound, how many notes it plays, its pattern, all its
/// loops, its place in the mix and its lane in the song.
std::string dumpWholeTrack(AudioEngine& eng, int track, const std::string& presetName);
/// @brief Load that into a track. Returns false, with the engine untouched, when `jsonText` isn't such a track.
bool applyWholeTrack(AudioEngine& eng, int track, const std::string& jsonText, const Takes& takes = {});

enum class PresetKind { Sound, Setup };
enum class PresetResult { Ok, BadName, NotFound, AlreadyExists, FactoryPreset, Unreadable, WriteFailed };

/// @brief Return a sentence that tells the user what went wrong, or an empty one for Ok.
const char* presetMessage(PresetResult r);

/// @brief Report whether `name` can be a preset's file name: not empty, too long, hidden or a path.
bool validPresetName(const std::string& name);

/// @brief One line of the preset list or the setup list.
struct PresetEntry {
    std::string name;
    int category = kOtherCategory;  // position in kPresetCategories; setups have none
    bool own = false;               // the user's own file, which may be renamed, moved and deleted
    std::filesystem::path path;     // empty for Init when there is no file for it
};

/// @brief The presets and setups on disk, and which preset each track plays.
///
/// There are read-only files that came with the program, and the user's own. An own file with the same name
/// as a factory one takes its place; deleting it brings the factory one back.
///
/// Files that older versions saved held all tracks. Those with one track count as presets, and those with
/// more as setups.
class PresetStore {
public:
    PresetStore(std::filesystem::path factoryDir, std::filesystem::path userDir);

    void scan();
    /// Every preset: Init first, then category by category, each in alphabetical order.
    const std::vector<PresetEntry>& sounds() const { return sounds_; }
    /// Every setup in alphabetical order.
    const std::vector<PresetEntry>& setups() const { return setups_; }
    /// True when `name` is one of the user's own files, which may be renamed and deleted.
    bool isOwn(PresetKind kind, const std::string& name) const;

    // One track. None of these touches another track, the track count, the mixer or the tempo.

    /// Name of the preset that a track plays.
    const std::string& current(int track) const { return slot(track).name; }
    /// @brief Return what to call a track: the name that the user gave it, or else its preset's.
    std::string shownName(AudioEngine& eng, int track) const;
    /// @brief Return that for all tracks.
    TrackNames shownNames(AudioEngine& eng) const;
    /// Its place in sounds(), or 0.
    int index(int track) const;
    /// @brief Load a preset into a track. What the track plays stays: a pattern or arpeggio that the user made,
    /// and any pattern when the preset has none. Otherwise the preset brings its own.
    /// @param fresh Replace that too.
    PresetResult load(AudioEngine& eng, int track, const std::string& name, bool fresh = false);
    /// @brief Report whether a preset is made for the kind of track that `track` is. The user's own always are.
    static bool suits(const PresetEntry& preset, Track& track) {
        return preset.own || preset.name == "Init" || (preset.category == kMicCategory) == track.mic().on();
    }
    /// Whether the last load() left the track's pattern and arpeggiator alone.
    bool keptNotes(int track) const { return slot(track).kept; }
    /// Whether the preset has a pattern of its own that wasn't loaded then.
    bool hasOtherNotes(int track) const { return slot(track).otherNotes; }
    /// @brief Load the pattern and arpeggiator of the track's preset after all. The sound stays as it is.
    PresetResult loadNotes(AudioEngine& eng, int track);
    /// @brief Load the preset `offset` places further on in sounds(), wrapping around, among those for this kind of track.
    PresetResult step(AudioEngine& eng, int track, int offset);
    /// @brief Save a track's sound to the user's folder.
    /// @param replace  False refuses to overwrite one of the user's presets.
    /// @param category Position in kPresetCategories, or -1 for that of the track's current preset.
    PresetResult save(AudioEngine& eng, int track, const std::string& name, bool replace, int category = -1);
    /// @brief Report whether the track differs from its preset as it was loaded or saved.
    bool edited(AudioEngine& eng, int track) const;
    /// @brief The same for the sound alone, without the pattern and arpeggiator.
    bool soundEdited(AudioEngine& eng, int track) const;
    /// Name of the preset whose unsaved changes were replaced by loading another one into `track`, or empty.
    const std::string& recoverable(int track) const { return slot(track).replaced.name; }
    /// @brief Bring those changes back. Unsaved changes made since then trade places with them.
    void recover(AudioEngine& eng, int track);

    // All tracks at once.

    /// Name of the setup that was loaded or saved last, or empty.
    const std::string& currentSetup() const { return setup_; }
    PresetResult loadSetup(AudioEngine& eng, const std::string& name);
    PresetResult saveSetup(AudioEngine& eng, const std::string& name, bool replace);
    /// @brief Start over with one track that plays Init.
    void clear(AudioEngine& eng);
    /// @brief Take one track away. The others keep their sound, loop and place in the mix.
    void removeTrack(AudioEngine& eng, int track);
    /// @brief Replace all tracks with those of a setup that isn't in the list, such as a project's.
    /// They can always be brought back with restoreTracks().
    PresetResult loadSetupText(AudioEngine& eng, const std::string& text, const Takes& takes = {});
    /// @brief Add a track that dumpWholeTrack() returned, behind the others, and select it.
    /// @return False when it isn't one, or all eight tracks are in use.
    bool importTrack(AudioEngine& eng, const std::string& text, const Takes& takes = {});
    /// @brief Add a track behind the others and select it.
    ///
    /// A track that was removed comes back with everything it had, if it is of the wanted kind.
    /// @param mic Whether it is to take its sound from the microphone.
    void addTrack(AudioEngine& eng, bool mic);
    /// The presets that the tracks play.
    TrackNames names() const;
    /// Goes up whenever other tracks can be brought back than before. For an undo that must fit what it undoes.
    int replacements() const { return replacements_; }
    /// @brief Report whether something changed since everything was loaded, started new or saved, so that it could be lost.
    bool unsaved(AudioEngine& eng) const;
    /// @brief Say that everything was saved elsewhere, as in a project.
    void markSaved(AudioEngine& eng);
    /// Whether there are tracks to bring back from before the last of these.
    bool canRestoreTracks() const { return !before_.text.empty(); }
    /// @brief Bring them back. The tracks as they are now trade places with them.
    void restoreTracks(AudioEngine& eng);

    // Files.

    /// @brief Load a preset into the first track, or else the setup with that name.
    PresetResult loadNamed(AudioEngine& eng, const std::string& name);
    PresetResult rename(PresetKind kind, const std::string& from, const std::string& to);
    PresetResult remove(PresetKind kind, const std::string& name);
    /// @brief Return the file of one of the user's own presets, or nothing if it isn't one.
    std::optional<std::string> ownText(const std::string& name) const;
    /// @brief Add a preset that came from somewhere else. One with the same name is left as it is.
    PresetResult addOwn(const std::string& name, const std::string& text);
    /// @brief Move one of the user's presets to another category. Its sound stays as it was saved.
    PresetResult setCategory(const std::string& name, int category);

private:
    struct Snapshot {
        std::string name;
        std::string text;
    };
    /// What the store knows about one track.
    struct Slot {
        std::string name = "Init";
        std::string clean;    // the sound as loaded or saved
        Snapshot replaced{};
        std::string notes{};  // the pattern and arpeggiator as a preset or setup brought them
        bool kept = false;
        bool otherNotes = false;
    };
    using Slots = std::array<Slot, kMaxTracks>;
    /// All tracks as they were, with their names and unsaved changes.
    struct Everything {
        std::string setup;
        std::string text;
        Slots slots{};
        Takes takes{};
        std::string saved{};  // saved_ at that time
    };
    const Slot& slot(int track) const { return slots_[static_cast<std::size_t>(track)]; }
    Slot& slot(int track) { return slots_[static_cast<std::size_t>(track)]; }
    const PresetEntry* find(PresetKind kind, const std::string& name) const;
    std::filesystem::path userPath(PresetKind kind, const std::string& name) const;
    Everything everything(AudioEngine& eng) const;
    void keepTracks(AudioEngine& eng);
    void tracksReplaced(AudioEngine& eng);

    std::filesystem::path factoryDir_, userDir_;
    std::vector<PresetEntry> sounds_, setups_;
    Slots slots_{};
    std::string setup_;
    std::string cleanTracks_;  // all tracks right after they were replaced together
    std::string saved_;        // all tracks as they were saved or loaded last
    Everything before_{};
    int replacements_ = 0;
};

}  // namespace synth
