// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/ring_buffer.h"
#include "tape/midi_file.h"
#include "tape/record_format.h"
#include "tape/wav_file.h"
#include "track/track_manager.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace synth {

/// @brief Return the folder that `f` means: its own, or Synthia's in the user's music folder.
std::filesystem::path recordFolder(const RecordFormat& f);

/// @brief Return `text` as a part of a file name: letters, digits and a few signs, with - for the rest. May be empty.
std::string plainName(const std::string& text);

/// @brief Return a file name without its ending: the time, and what it is.
/// @param seconds Since 1970. Shown in local time.
std::string recordingName(int64_t seconds, const std::string& what);

/// @brief A finished recording in a folder.
struct Recording {
    std::string name;  // without the ending
    std::filesystem::path path;
};
/// @brief List the recordings in a folder with this ending, newest first.
std::vector<Recording> listRecordings(const std::filesystem::path& folder, const char* extension);

/// @brief Records the mix and single tracks to files, and plays recordings back.
///
/// The audio thread only moves samples and notes in and out of queues. A thread of its own does the rest, so a
/// slow disk never disturbs the sound. Recording starts and ends on a block of the audio thread.
class Recorder {
public:
    Recorder();
    ~Recorder();
    Recorder(const Recorder&) = delete;
    Recorder& operator=(const Recorder&) = delete;

    // --- For the panel and controllers ---
    /// @brief Say how to save the mix, for recordings that start from now on.
    void setMixFormat(const RecordFormat& f);
    /// @brief Say how to save a track, and what to call it.
    void setTrackFormat(int track, const RecordFormat& f, const std::string& name);

    /// @brief Start or stop recording the mix. Starting ends playback.
    void recordMix(bool on);
    bool recordingMix() const { return mixWanted_; }
    /// Seconds of the mix recorded so far.
    double mixSeconds() const;
    /// Whether a track is being saved to a file now.
    bool recordingTrack(int track) const;

    /// @brief Choose the recording to play. It starts at the beginning and stands still.
    void choose(const std::filesystem::path& path);
    /// @brief Have nothing to play.
    void eject();
    std::filesystem::path chosen() const;
    /// @brief Play on from where it is, or from the start if it is at the end. Ends a recording of the mix first.
    void play();
    /// @brief Play only a part. Places are in seconds.
    void play(double from, double to);
    void pause();
    /// @param share 0 for the beginning, 1 for the end.
    void seek(double share);
    bool playing() const { return playing_; }
    /// Where playback is and how long the recording is, in seconds.
    double position() const;
    double length() const { return length_; }

    /// @brief Return `count` levels, 0..1, that show how loud the recording is over time, as it is after editing.
    std::vector<float> picture(int count) const;

    /// @brief Return how the chosen recording is edited. It has no pieces while nothing is chosen.
    Sound edits() const;
    /// @brief Play the chosen recording like this from now on. Its file stays as it is.
    /// @param path The recording that `sound` is about. If another one was chosen meanwhile, nothing happens.
    void edit(const std::filesystem::path& path, Sound sound);
    /// Whether the chosen recording has edits that are not in a file yet.
    bool edited() const;
    /// @brief Write the edited recording into a new file and choose that. Edits are also written, but without choosing
    /// the new file, when another recording is chosen, a new one begins, or the program ends.
    void saveEdits();
    /// @brief Forget the edits, for example because the recording is going to be deleted.
    void dropEdits();
    /// @brief Return the loudest sample of the chosen file itself between two of its samples.
    float originalPeak(int64_t from, int64_t to) const;
    /// Samples per second in the chosen file.
    int originalRate() const { return originalRate_; }
    /// Changes whenever originalPeak() may return something else.
    int peakVersion() const { return peakVersion_; }
    /// @brief Return the next thing the user should know, such as a full disk.
    std::optional<std::string> takeMessage();
    /// Changes whenever a file was finished.
    int filesWritten() const { return filesWritten_; }
    /// @brief Wait until everything that was recorded so far is on the disk. For tests and the end of the program.
    void settle();

    // --- For the audio thread ---
    /// @brief Return `frames` stereo samples of the recording that plays, or nullptr.
    const float* playBlock(int frames);
    /// @brief Take in a block, after everything was mixed.
    void recordBlock(const float* mix, int frames, float bpm, TrackManager& tracks);

    /// @brief Follow a changed sample rate. Only while the audio thread stands still.
    void prepare(float sampleRate);

private:
    static constexpr int kChannels = kMaxTracks + 1;  // the tracks, and the mix as the last one
    static constexpr int kMix = kMaxTracks;

    struct Event {
        enum class Kind : uint8_t { Start, Midi, Stop };
        Kind kind = Kind::Midi;
        TimedMidi midi;    // for Start, its bpm is the tempo; for Stop, its frame is the length
        float rate = 0.f;  // for Start
    };
    /// The way of one source from the audio thread to its files.
    struct Channel {
        RingBuffer<float, 1u << 19> sound;  // more than five seconds, for disks that take a break
        RingBuffer<Event, 4096> events;
        // audio thread
        bool capturing = false;
        bool withSound = false;
        uint64_t frames = 0;
        float bpm = 0.f;
        // both
        std::atomic<bool> lost{false};
        std::atomic<uint64_t> shown{0};
        // file thread
        bool open = false;
        bool failed = false;
        uint64_t written = 0;
        uint64_t updated = 0;
        double rate = 48000.0;
        RecordFormat format;
        std::filesystem::path base;  // without the ending
        std::string title;
        std::optional<WavWriter> wav;
        std::vector<TimedMidi> notes;
    };
    struct Source {
        RecordFormat format;
        std::string name = "mix";
    };

    void capture(Channel& c, bool wanted, const float* l, const float* r, int stride, int frames, float bpm, Track* track);

    void ask(std::function<void()> job);
    void run();
    bool work();
    bool anyOpen() const;
    bool drain(int index);
    void beginFile(int index, const Event& e);
    void endFile(int index, uint64_t frames);
    void feedPlayback();
    void loadChosen(const std::filesystem::path& path);
    void rebuildPlayer();
    void startPlayback(uint64_t frame, uint64_t end = 0);
    void scan();
    float peakIn(int64_t from, int64_t to) const;
    void keepEdits(bool thenChoose);
    bool saveStep();
    void tell(std::string message);

    std::array<std::atomic<Channel*>, kChannels> channels_{};  // made when first needed, and kept
    std::array<std::unique_ptr<Channel>, kChannels> owned_;
    std::array<std::atomic<bool>, kMaxTracks> trackWav_{};
    std::array<std::atomic<bool>, kMaxTracks> trackMidi_{};
    std::atomic<bool> mixWanted_{false};
    std::atomic<int> filesWritten_{0};
    std::atomic<float> rate_{48000.f};

    // Playback
    RingBuffer<float, 1u << 17> playSound_;
    std::array<float, 2 * kMaxBlock> playOut_{};
    std::atomic<bool> playing_{false};     // what the user wants
    std::atomic<bool> feedDone_{false};    // the whole rest is in the queue
    std::atomic<bool> flush_{false};       // asks the audio thread to empty the queue
    std::atomic<uint64_t> playFrame_{0};
    std::atomic<double> length_{0.0};
    float playGain_ = 0.f;                 // audio thread
    std::optional<RateConverter> player_;  // file thread
    std::optional<WavReader> scan_;
    std::vector<float> scanned_;           // while a recording that was drawn along the way is measured exactly
    bool replacing_ = false;               // whether scan() fills that
    std::optional<uint64_t> seekTo_;
    uint64_t playEnd_ = 0;                 // where to stop, or 0 for the end
    std::atomic<bool> partOnly_{false};    // whether that is set
    std::atomic<int> originalRate_{48000}, peakVersion_{0};
    /// An edited recording on its way into a new file.
    struct Save {
        std::filesystem::path from, to;
        Sound sound;
        bool thenChoose = false;
        std::optional<SoundReader> reader{};
        std::optional<WavWriter> writer{};
    };
    std::deque<Save> saves_;
    bool fedAll_ = false;

    mutable std::mutex mutex_;  // guards the rest; the audio thread never takes it
    std::condition_variable wake_;
    std::deque<std::function<void()>> jobs_;
    std::array<Source, kChannels> sources_;
    std::deque<std::string> messages_;
    std::vector<float> peaks_;  // of the recording that is shown, one per kPeakFrames
    bool peaksExact_ = false;   // each one really stands for kPeakFrames
    std::filesystem::path chosen_;
    Sound edits_;               // how the chosen one is played
    bool playAfterRecording_ = false;
    bool quit_ = false;
    std::thread thread_;
};

}  // namespace synth
