// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/audio_engine.h"

#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace synth {

/// The kinds of sound that presets are sorted into, in the order the panel lists them. The last one takes
/// presets that don't name a kind.
inline constexpr std::array<const char*, 9> kPresetCategories{"Bass",      "Leads", "Keys",    "Plucks", "Pads",
                                                              "Sequences", "Drums", "Effects", "Other"};
constexpr int kOtherCategory = static_cast<int>(kPresetCategories.size()) - 1;

using VoiceNames = std::array<std::string, kMaxVoices>;

// A preset is the sound of one voice. A setup is all eight voices with the mixer, routing and tempo.

/// @brief Return one voice as a preset file: its sound, effects, arpeggiator and sequencer.
/// @param category A position in kPresetCategories.
std::string dumpPreset(Voice& voice, const std::string& name = {}, int category = kOtherCategory);

/// @brief Load a preset into one voice. Anything it leaves out gets its default, so no preset depends on the
/// one before.
/// @return False, with the voice untouched, when `jsonText` isn't a preset.
bool applyPreset(Voice& voice, const std::string& jsonText);

/// @brief Set every sound setting of every voice, the mixer, routing and tempo to its default.
void applyDefaults(AudioEngine& eng);

/// @brief Return all eight voices, the mixer, routing and tempo as a setup file.
/// @param voices The name of the preset that each voice plays.
std::string dumpSetup(AudioEngine& eng, const std::string& name = {}, const VoiceNames& voices = {});

/// @brief Load a setup. Anything it leaves out gets its default.
/// @return False, with the engine untouched, when `jsonText` isn't a setup.
bool applySetup(AudioEngine& eng, const std::string& jsonText);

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

/// @brief The presets and setups on disk, and which preset each voice plays.
///
/// There are read-only files that came with the program, and the user's own. An own file with the same name
/// as a factory one takes its place; deleting it brings the factory one back.
///
/// Files that older versions saved held all voices. Those with one voice count as presets, and those with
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

    // One voice. None of these touches another voice, the voice count, the mixer or the tempo.

    /// Name of the preset that a voice plays.
    const std::string& current(int voice) const { return slot(voice).name; }
    /// Its place in sounds(), or 0.
    int index(int voice) const;
    /// @brief Load a preset into a voice. What the voice plays stays: a pattern or arpeggio that the user made,
    /// and any pattern when the preset has none. Otherwise the preset brings its own.
    /// @param fresh Replace that too.
    PresetResult load(AudioEngine& eng, int voice, const std::string& name, bool fresh = false);
    /// Whether the last load() left the voice's pattern and arpeggiator alone.
    bool keptNotes(int voice) const { return slot(voice).kept; }
    /// Whether the preset has a pattern of its own that wasn't loaded then.
    bool hasOtherNotes(int voice) const { return slot(voice).otherNotes; }
    /// @brief Load the pattern and arpeggiator of the voice's preset after all. The sound stays as it is.
    PresetResult loadNotes(AudioEngine& eng, int voice);
    /// @brief Load the preset `offset` places further on in sounds(), wrapping around.
    PresetResult step(AudioEngine& eng, int voice, int offset);
    /// @brief Save a voice's sound to the user's folder.
    /// @param replace  False refuses to overwrite one of the user's presets.
    /// @param category Position in kPresetCategories, or -1 for that of the voice's current preset.
    PresetResult save(AudioEngine& eng, int voice, const std::string& name, bool replace, int category = -1);
    /// @brief Report whether the voice differs from its preset as it was loaded or saved.
    bool edited(AudioEngine& eng, int voice) const;
    /// @brief The same for the sound alone, without the pattern and arpeggiator.
    bool soundEdited(AudioEngine& eng, int voice) const;
    /// Name of the preset whose unsaved changes were replaced by loading another one into `voice`, or empty.
    const std::string& recoverable(int voice) const { return slot(voice).replaced.name; }
    /// @brief Bring those changes back. Unsaved changes made since then trade places with them.
    void recover(AudioEngine& eng, int voice);

    // All voices at once.

    /// Name of the setup that was loaded or saved last, or empty.
    const std::string& currentSetup() const { return setup_; }
    PresetResult loadSetup(AudioEngine& eng, const std::string& name);
    PresetResult saveSetup(AudioEngine& eng, const std::string& name, bool replace);
    /// @brief Start over with one voice that plays Init.
    void clear(AudioEngine& eng);
    /// @brief Give all eight voices the sound of `voice`, and share a keyboard's notes out among them.
    void spreadForChords(AudioEngine& eng, int voice);
    /// @brief Take one voice away. The others keep their sound, loop and place in the mix.
    void removeVoice(AudioEngine& eng, int voice);
    /// Whether there are voices to bring back from before the last of these three.
    bool canRestoreVoices() const { return !before_.text.empty(); }
    /// @brief Bring them back. The voices as they are now trade places with them.
    void restoreVoices(AudioEngine& eng);

    // Files.

    /// @brief Load a preset into the first voice, or else the setup with that name.
    PresetResult loadNamed(AudioEngine& eng, const std::string& name);
    PresetResult rename(PresetKind kind, const std::string& from, const std::string& to);
    PresetResult remove(PresetKind kind, const std::string& name);
    /// @brief Move one of the user's presets to another category. Its sound stays as it was saved.
    PresetResult setCategory(const std::string& name, int category);

private:
    struct Snapshot {
        std::string name;
        std::string text;
    };
    /// What the store knows about one voice.
    struct Slot {
        std::string name = "Init";
        std::string clean;    // the sound as loaded or saved
        Snapshot replaced{};
        std::string notes{};  // the pattern and arpeggiator as a preset or setup brought them
        bool kept = false;
        bool otherNotes = false;
    };
    using Slots = std::array<Slot, kMaxVoices>;
    /// All voices as they were, with their names and unsaved changes.
    struct Everything {
        std::string setup;
        std::string text;
        Slots slots{};
    };
    const Slot& slot(int voice) const { return slots_[static_cast<std::size_t>(voice)]; }
    Slot& slot(int voice) { return slots_[static_cast<std::size_t>(voice)]; }
    const PresetEntry* find(PresetKind kind, const std::string& name) const;
    std::filesystem::path userPath(PresetKind kind, const std::string& name) const;
    Everything everything(AudioEngine& eng) const;
    void keepVoices(AudioEngine& eng);
    void voicesReplaced(AudioEngine& eng);

    std::filesystem::path factoryDir_, userDir_;
    std::vector<PresetEntry> sounds_, setups_;
    Slots slots_{};
    std::string setup_;
    std::string cleanVoices_;  // all voices right after they were replaced together
    Everything before_{};
};

}  // namespace synth
