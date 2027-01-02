// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/shared.h"
#include "engine/final_mixer.h"
#include "engine/track_pool.h"
#include "track/track.h"

#include <algorithm>
#include <array>

namespace synth {

/// Most MIDI messages that one block can hold.
constexpr int kMaxEvents = 512;

/// @brief Which tracks a note reaches: the one for its MIDI channel, the next free one, all of them at once, or
/// the one that is selected on the panel.
/// Presets store these numbers.
enum class Routing { ByChannel, RoundRobin, Layered, Selected };
constexpr int kRoutingCount = 4;

/// @brief Owns the tracks: sends them notes, renders them and mixes them.
class TrackManager {
public:
    TrackManager();
    void prepare(float sampleRate, int maxBlock);
    void reset();
    /// @brief Render and mix one block.
    /// @param events MIDI in time order.
    /// @param tape   A recording to play along, as interleaved stereo, or nullptr.
    void process(float* interleavedStereo, int frames, const Context& ctx, const MidiEvent* events, int eventCount,
                 const float* tape = nullptr);
    /// @brief Fade every track out and clear all tails. Audio thread only.
    void silenceAll();

    // Settings, for any thread.
    void setTrackCount(int n);
    int trackCount() const { return count_; }
    void setRouting(Routing r) { routing_ = static_cast<int>(r); }
    Routing routing() const { return static_cast<Routing>(routing_.get()); }
    /// @brief Select a track. The others stop recording steps, because the keys don't go there any more.
    void setSelected(int i) {
        const int now = std::clamp(i, 0, trackCount() - 1);
        selected_ = now;
        for (int v = 0; v < kMaxTracks; ++v)
            if (v != now) track(v).seq().setRecording(false);
    }
    int selectedIndex() const { return selected_; }
    /// @brief Start or stop recording into a track's loop. Tracks that share a keyboard record together.
    void setRecording(int track, bool on);
    /// @brief Start or stop a track's loop. Tracks that share a keyboard loop together.
    void setLooping(int track, bool on);
    /// Whether any track in use listens to the microphone.
    bool wantsMic() const {
        for (int v = 0; v < trackCount(); ++v)
            if (tracks_[static_cast<std::size_t>(v)].mic().on()) return true;
        return false;
    }
    /// Whether one keyboard plays several tracks, so that a chord is spread over them.
    bool sharesKeyboard() const { return routing() == Routing::RoundRobin || routing() == Routing::Layered; }
    void setParallel(bool on) { parallel_ = on; }
    /// @brief Limit how many threads prepare() starts. 0 renders everything on the calling thread.
    void limitWorkers(int most) { mostWorkers_ = std::clamp(most, 0, kMostWorkers); }
    bool parallel() const { return parallel_; }

    Track& track(int i) { return tracks_[static_cast<std::size_t>(std::clamp(i, 0, kMaxTracks - 1))]; }
    Track& selected() { return track(selected_); }
    FinalMixer& mixer() { return mixer_; }
    const FinalMixer& mixer() const { return mixer_; }

    /// A track's last block, before the mixer. Audio thread only.
    const float* left(int v) const { return left_[static_cast<std::size_t>(v)].data(); }
    const float* right(int v) const { return right_[static_cast<std::size_t>(v)].data(); }
    /// The selected track's last block, for the scope. Audio thread only.
    const float* selectedLeft() const { return left_[static_cast<std::size_t>(selected_.get())].data(); }
    const float* selectedRight() const { return right_[static_cast<std::size_t>(selected_.get())].data(); }

private:
    /// Round robin may add a note-off to every note-on, hence twice.
    static constexpr int kEventsPerTrack = 2 * kMaxEvents;
    /// With more threads, waking them costs more than they save, and the panel needs a core too.
    static constexpr int kMostWorkers = 7;
    struct Inbox {
        std::array<MidiEvent, kEventsPerTrack> events{};
        int count = 0;
    };

    void route(const MidiEvent& e);
    int pickTrack(int note);
    void send(int track, const MidiEvent& e);
    void sendToAll(const MidiEvent& e);
    void followSettings();

    std::array<Track, kMaxTracks> tracks_;
    std::array<Inbox, kMaxTracks> inbox_{};
    std::array<std::array<float, kMaxBlock>, kMaxTracks> left_{};
    std::array<std::array<float, kMaxBlock>, kMaxTracks> right_{};
    FinalMixer mixer_{};
    TrackPool pool_;
    Shared<int> count_{2};
    Shared<int> selected_{0};
    Shared<int> routing_{0};
    Shared<bool> parallel_{true};
    int mostWorkers_ = kMostWorkers;
    int liveCount_ = 2;                     // track count and routing that the audio thread last acted on
    Routing liveRouting_ = Routing::ByChannel;
    int liveSelected_ = 0;
    std::array<int, kMaxTracks> noteOf_{};  // round robin: the key each track plays, or -1
    std::array<uint32_t, kMaxTracks> age_{};
    uint32_t clock_ = 0;
};

}  // namespace synth
