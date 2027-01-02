// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "control/controllers.h"
#include "edit/sound_edit.h"
#include "engine/audio_engine.h"
#include "gui/mix_picture.h"
#include "gui/prefs.h"
#include "gui/theme.h"
#include "presets/preset_store.h"
#include "project/project.h"

#include <array>
#include <utility>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace synth {

/// @brief What the panel shows about the microphone.
struct MicInfo {
    std::vector<std::string> devices;  // without the system default
    bool wanted = false;               // whether a track listens to it
    bool running = false;
    std::string status;                // which one it is, or why there is none
    int channels = 1;
};

/// @brief What the panel shows about the machine it runs on. The host fills it in before each frame.
struct HostInfo {
    std::vector<std::string> audioDevices;  // without the system default
    bool audioRunning = false;
    std::string audioStatus;                // what is running, or why nothing is
    std::vector<std::string> midiDevices;
    std::string midiProblem;                // empty while MIDI input works
    MicInfo mic;
};

/// @brief The fonts at the current size.
struct Fonts {
    ImFont* bold = nullptr;
    ImFont* small = nullptr;
    float px = 16.f;  // height of the normal font in pixels
};

struct PlayingKey {
    int channel = 0;
    int note = 0;
};

/// @brief What the user wants to do that would take away what is open.
enum class Leave { Nothing, NewProject, Close };

/// @brief Everything the panel remembers between frames.
///
/// The host reads `prefs` after each frame. A changed device, buffer, font or theme there is the
/// panel's way of asking for it.
struct PanelState {
    UiPrefs prefs;
    bool refreshDevices = false;  // set by the panel, cleared by the host

    int editStep = 0;             // the step whose fields are shown, and its row
    int editRow = 0;
    /// What dragging a step does. It is decided by the direction in which the drag begins.
    enum class StepDrag { None, Note, Move };
    StepDrag stepDrag = StepDrag::None;
    int dropStep = 0;             // where a step that is being moved would go
    std::optional<std::vector<SeqStep>> copiedSteps;  // row by row
    std::array<std::vector<SeqStep>, kMaxTracks> clearedSteps{};  // what Clear took away from each track
    /// A block of the song that is being moved or stretched.
    struct SongDrag {
        int track = 0;
        SongBlock block{};
        bool stretch = false;
        int grab = 0;  // how many bars into the block the mouse took it
    };
    std::optional<SongDrag> songDrag;
    std::optional<std::pair<int, SongBlock>> songBlock;  // the one that is selected, with its track
    /// A fade of a block that is being dragged by its handle.
    struct FadeDrag {
        int track = 0;
        SongBlock block{};
        bool out = false;  // the fade at the end
    };
    std::optional<FadeDrag> fadeDrag;
    std::optional<double> markerDrag;  // where the marker is being dragged to, in quarter notes
    float markerGrab = 0.f;            // how far from it the mouse took it, in pixels
    double markerSeen = 0.0;           // where it was in the last frame
    bool markerChosen = false;         // the arrow keys move it
    bool songFaders = false;           // the timeline shows the faders instead of the blocks
    /// A keyframe that is being dragged.
    struct KeyDrag {
        int fader = 0;
        FaderKeys rest{};    // the others
        bool still = false;  // it was only clicked so far
        int at = 0;
    };
    std::optional<KeyDrag> keyDrag;
    std::optional<std::pair<int, int>> faderKey;            // the one that is selected: its fader and place
    std::array<FaderKeys, kMasterFader + 1> faderMoves{};   // moves that are being recorded
    std::array<float, kMasterFader + 1> faderRest{};        // where each fader stood before
    int stripShown = 0;                                     // the track that the mixer last moved into view
    int faderTracks = 0;                                    // how many tracks there were in the last frame
    float songZoom = 0.f;         // width of a bar in ems, or 0 to fit the song
    float songBarW = 1.f;         // as it is drawn now
    std::array<std::pair<int, int>, kMaxTracks> loopSizes{};  // chosen loop and its notes in the last frame
    std::string nameBuffer;
    int saveCategory = 0;         // chosen in Save as
    int browseCategory = -1;      // what the preset list shows: a category, or one of the kBrowse values
    std::array<bool, kMaxTracks> edited{};  // sounds with changes that aren't saved; looked up twice a second
    double editedCheck = 0.0;     // when to look again
    bool help = false;            // in help mode, clicks explain things
    std::string helpTopic;        // what was clicked, see findHelp()
    std::string helpReveal;       // what to scroll to
    bool mapping = false;         // in mapping mode, clicks choose what a controller should do
    std::string mapTarget;        // what was chosen, see ControlTargets
    std::string mapNote;          // what happened last in mapping mode
    std::optional<HeardControl> mapHeard;  // the control that mapNote is about
    std::string openFolder;       // set by the panel for the host to show in a file manager, then cleared
    std::array<std::pair<RecordFormat, std::string>, kMaxTracks> sentFormats{};  // what the recorder knows already
    /// Saving and opening projects and tracks.
    struct Exports {
        std::string name;                   // of the project, as typed
        std::string path;                   // of something to open, as typed
        std::vector<ExportEntry> found;     // what the open menu lists
        std::shared_ptr<ExportJob> job;     // while files are being written
        std::string note;                   // what else to say when they are done
        std::deque<std::pair<ExportPlan, std::string>> waiting;  // written after that, with their notes
        std::optional<UiPrefs> before;      // the preferences before a project was opened
        int replacements = 0;               // PresetStore::replacements() right after that
    };
    Exports exports;
    /// The window that edits takes and recordings of the mix.
    struct SoundEditor {
        /// What the editor knows about one sound. It is kept when another one is edited, so that Undo still works.
        struct Session {
            TakePtr original{}, shown{};     // of a take: before editing, and as it plays now
            std::filesystem::path path{};    // of a recording of the mix
            EditHistory history = newHistory(0);
            std::shared_ptr<WavReader> file{};
            SoundRange selection{};          // in samples, as is the rest
            int64_t mark = 0;                // where a click was
            double from = 0.0, to = 0.0;     // what the picture shows
            bool whole = true;               // that is everything
            Sound copied{};
            int64_t anchor = 0;              // the end of the selection that stays while the other one is dragged
            float pressedAt = 0.f;
            bool moved = false, keepAll = false;
            int revision = 0;                // changes with the sound
            /// The picture, and what it was made from.
            struct Drawn {
                int revision = -1, version = 0, columns = 0;
                double from = 0.0, to = 0.0;
                std::vector<float> levels{};
                bool sameAs(const Drawn& o) const {
                    return revision == o.revision && version == o.version && columns == o.columns && from == o.from && to == o.to;
                }
            } drawn{};
        };
        bool open = false, focused = false;
        bool appeared = false;               // since the last frame
        int track = -1;                      // of a take, or -1 for the mix
        int slot = 0;                        // and its loop
        bool snap = false;                   // to beats
        int made = 0;                        // takes made so far, for their names
        std::map<std::pair<int, int>, Session> sessions;  // by track and loop
    };
    SoundEditor soundEditor;
    /// On the way to a new project, or out of Synthia.
    struct Leaving {
        enum class Step { None, Ask, Save, Write };  // ask whether to save, save, and write the sound files
        Leave what = Leave::Nothing;
        Step step = Step::None;
        bool shown = false;  // whether the menu or question of this step was opened
    };
    Leaving leaving;
    bool closeAsked = false;      // the window is to be closed; set by the host
    bool quit = false;            // set by the panel when the host may end
    std::string droppedPath;      // a file or folder that was dropped on the window; set by the host
    std::vector<Recording> recordings;       // in the mix's folder
    bool tapeReady = false;                  // the newest recording was put in at the start
    std::string recordingsFrom;              // the folder they were read from
    int recordingsCount = -1;                // and Recorder::filesWritten() then
    std::string message;          // shown for a few seconds after something went wrong or was saved
    double messageUntil = 0.0;
    int octave = 4;               // of the computer keyboard's lower row
    std::map<int, PlayingKey> typedKeys;    // by ImGuiKey
    std::optional<PlayingKey> mouseKey;
    std::deque<float> scope;      // recent output of the selected track
    MixPicture mixPicture;        // what the visualizer shows
    Bands shownNow{};             // its line for "right now", which moves smoothly
    float shownOffset = 0.f;      // and where it draws the level of finished songs
    bool mixHeard = false;        // whether there was sound in the last frame
    int toneRange = -1;           // the range that it explains, or -1 for all
    float outputLevel = 0.f;      // peak that falls slowly, for the master meter
    float micLevel = 0.f;         // and for the microphone
    MicInfo mic;                  // from the host, for this frame
    int scrollToEffect = -1;
};

/// @brief Draw one frame of the whole panel and act on what the user does.
void drawPanel(PanelState& state, AudioEngine& engine, PresetStore& presets, Controllers& controllers, const HostInfo& host,
               const Theme& theme, const Fonts& fonts);

}  // namespace synth
