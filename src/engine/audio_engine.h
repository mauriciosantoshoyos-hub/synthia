// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/metronome.h"
#include "engine/midi_event.h"
#include "engine/ring_buffer.h"
#include "notes/clock.h"
#include "notes/song.h"
#include "tape/recorder.h"
#include "track/track_manager.h"

#include <array>

namespace synth {

/// @brief The whole instrument, without any audio, MIDI or window library.
///
/// Threads: one thread renders with process(). The panel changes parameters (each one is a lock-free
/// shared value) and sends notes with pushMidi(). A MIDI driver thread sends its events with
/// pushDeviceMidi(). prepare() and reset() may only run while nothing else uses the engine.
class AudioEngine {
public:
    static constexpr int kScopeCap = 8192;

    AudioEngine();
    void prepare(float sampleRate, int blockSize);
    void reset();

    /// @brief Render `frames` samples of interleaved stereo.
    /// @param events    MIDI from the host, in time order, with sampleOffset set.
    /// @param blockTime Host time of the call, on the same clock as MidiEvent::time. 0 if unknown.
    void process(float* interleavedStereo, int frames, const MidiEvent* events, int eventCount,
                 double blockTime = 0.0);

    void pushMidi(const MidiEvent& ev) { if (matters(ev)) panelMidi_.push(ev); }
    void pushDeviceMidi(const MidiEvent& ev) { if (matters(ev)) deviceMidi_.push(ev); }
    /// @brief Silence everything at the start of the next block, and stop the transport so that
    /// no sequencer starts up again. Any thread.
    void panic() {
        clock_.setPlaying(false);
        panic_ = true;
    }

    /// @brief Start or stop recording a track, into its loop and to files, as it is set up.
    ///
    /// Starting also selects the track, so that what is played next goes to the track that listens. If it fills
    /// the loop, that also turns the loop on and starts the transport.
    void record(int track, bool on) {
        if (on) tracks_.setSelected(track);
        tracks_.setRecording(track, on);
        if (on && tracks_.track(track).looper().filling()) clock_.setPlaying(true);
    }
    /// @brief Start or stop recording keys into a track's sequencer steps. Starting also selects the track.
    ///
    /// While the transport runs, the sequencer is switched on, so that the keys follow its rhythm. While it
    /// stands still, they fill one step after the other.
    void recordSteps(int track, bool on) {
        if (on) tracks_.setSelected(track);
        Sequencer& seq = tracks_.track(track).seq();
        if (on && clock_.playing()) seq.setParam(Sequencer::POn, 1.f);
        seq.setRecording(on);
    }
    /// @brief Start or stop a track's loop. Starting also starts the transport, and ends the song, which would
    /// decide what is heard.
    void loop(int track, bool on) {
        if (on) song_.setOn(false);
        tracks_.setLooping(track, on);
        if (on) clock_.setPlaying(true);
    }

    /// @brief Connect a recorder, or take it off with nullptr. Only while nothing renders. It must outlive its use here.
    void attach(Recorder* recorder) {
        recorder_ = recorder;
        if (recorder) recorder->prepare(sampleRate_);
    }
    Recorder* recorder() const { return recorder_; }
    /// @brief Play the recording that is chosen, or pause it. The transport stops, or both would sound at once.
    void playRecording(bool on) {
        Recorder* const r = recorder_;
        if (!r) return;
        if (!on) return r->pause();
        clock_.setPlaying(false);
        r->play();
    }

    /// @brief Record the song into a file from its first bar to its end, and until its echoes have faded.
    /// @param on False stops both at once.
    void recordSong(bool on);
    bool recordingSong() const { return recordingSong_; }

    TrackManager& tracks() { return tracks_; }
    Song& song() { return song_; }
    Clock& clock() { return clock_; }
    Metronome& metronome() { return metronome_; }

    float sampleRate() const { return sampleRate_; }
    int blockSize() const { return blockSize_; }
    float latencyMs() const { return 1000.f * static_cast<float>(blockSize()) / sampleRate(); }

    /// The selected track's output, for the panel's scope and spectrum.
    RingBuffer<float, kScopeCap>& scope() { return scope_; }
    /// @brief Return the loudest output sample since the last call.
    float takeOutputPeak() { return peak_.exchange(0.f); }
    /// Share of the available time that rendering takes, 0..1.
    float load() const { return load_; }
    /// The last note-on from any source as (channel << 8 | note), or -1.
    int lastNote() const { return lastNote_; }

private:
    int untilSongEnds(int frames);
    void followSongRecording(const float* out, int frames);
    void processChunk(float* out, int frames, const MidiEvent* events, int eventCount);

    int collect(const MidiEvent* events, int eventCount, int frames, double blockTime);

    Context ctx_{};
    Clock clock_{};
    Metronome metronome_{};
    Song song_{};
    TrackManager tracks_{};
    Shared<bool> recordingSong_{false};
    int quietFor_ = 0, tailFor_ = 0;  // samples since the recorded song ended
    RingBuffer<MidiEvent, 256> panelMidi_{};
    RingBuffer<MidiEvent, 1024> deviceMidi_{};
    RingBuffer<float, kScopeCap> scope_{};
    std::array<MidiEvent, kMaxEvents> events_{};  // this block's messages in time order
    Shared<float> sampleRate_{48000.f};
    Shared<int> blockSize_{256};
    Shared<float> peak_{0.f};
    Shared<float> load_{0.f};
    Shared<int> lastNote_{-1};
    Shared<bool> panic_{false};
    std::atomic<Recorder*> recorder_{nullptr};
};

}  // namespace synth
