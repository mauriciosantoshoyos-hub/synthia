// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/smoother.h"
#include "engine/metronome.h"
#include "engine/midi_event.h"
#include "engine/ring_buffer.h"
#include "mic/latency_meter.h"
#include "mic/mic_input.h"
#include "notes/clock.h"
#include "notes/song.h"
#include "tape/recorder.h"
#include "track/track_manager.h"

#include <array>
#include <cmath>
#include <span>

namespace synth {

/// @brief One moment of the full mix, and of each track before the mixer. Everything is a pair of left and right.
struct MixFrame {
    std::array<float, 2> mix{};
    std::array<std::array<float, 2>, kMaxTracks> tracks{};
};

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
    ///
    /// A mic track records one round of its loop and then stops by itself. If the transport stands still, a bar is
    /// counted in first, because nobody can press a button and sing at the same moment.
    void record(int track, bool on) {
        if (on) tracks_.setSelected(track);
        if (tracks_.track(track).mic().on()) return recordMic(track, on);
        tracks_.setRecording(track, on);
        if (on) tracks_.track(track).letLoopWait(false);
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
        if (on) tracks_.track(track).letSequencerWait(false);
        seq.setRecording(on);
    }
    /// @brief Start or stop a track's loop. Starting also starts the transport, and ends the song, which would
    /// decide what is heard.
    void loop(int track, bool on) {
        if (on) song_.setOn(false);
        tracks_.setLooping(track, on);
        for (int v = 0; on && v < tracks_.trackCount(); ++v)
            if (v == track || tracks_.sharesKeyboard()) tracks_.track(v).letLoopWait(false);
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
    /// @brief Play a part of the chosen recording. The transport stops.
    /// @param from,to Seconds in the recording as it is after editing.
    void playRecording(double from, double to) {
        Recorder* const r = recorder_;
        if (!r) return;
        clock_.setPlaying(false);
        r->play(from, to);
    }

    /// @brief Record the song into a file from its first bar to its end, and until its echoes have faded.
    /// @param on False stops both at once.
    void recordSong(bool on);
    bool recordingSong() const { return recordingSong_; }

    // The microphone.
    /// @brief Bring sound from the microphone. Its device's thread only.
    void pushMic(std::span<const float> mono) { mic_.push(mono); }
    /// @brief Return the loudest sample from the microphone since the last call.
    float takeMicPeak() { return mic_.takePeak(); }
    /// @brief Say how much later a singer is recorded than they heard the music, or a negative number for a guess
    /// from the sizes of the buffers.
    void setMicDelay(float ms) { micDelayMs_ = ms; }
    /// The delay that recordings make up for, in samples.
    int micDelay() const {
        const float ms = micDelayMs_;
        // Two blocks are on their way to the speakers at any time.
        const float frames = ms >= 0.f ? 0.001f * ms * sampleRate_ : 2.f * static_cast<float>(blockSize_.get()) + mic_.waiting();
        return static_cast<int>(std::lround(frames));
    }
    LatencyMeter& latencyMeter() { return meter_; }
    /// Beats left until a counted-in recording begins, or 0.
    int countIn() const { return countShown_; }

    /// @brief Play or stop one track's sequencer, and nothing else. Starting it ends the song, which would decide what is heard.
    ///
    /// If nothing plays yet, only this sequencer starts, at step 1; what else is switched on waits for Play. If something
    /// plays already, it joins in. Stopping it leaves everything else alone. Only when nothing else plays, the transport stops.
    void playSequencer(int track, bool on);
    /// Whether a track's sequencer plays now by its own switch.
    bool playingSequencer(int track) { return clock_.playing() && !song_.on() && tracks_.track(track).sequencerRuns(); }

    // The song's own buttons. They work the same transport as Play, so loops and sequencers stop and start with it.
    /// @brief Play the song from the marker, or pause it: then the marker stays where the music was.
    void playSong(bool on);
    /// @brief Stop, with the marker back where it began. Once more, and it goes to bar 1.
    void stopSong();
    /// @brief Put the marker somewhere, in quarter notes. If the song plays, it goes on from there.
    void seekSong(double beat);
    /// Whether the song is what plays now.
    bool playingSong() const { return song_.on() && clock_.playing(); }
    /// Where the marker is, in quarter notes.
    double songPlace() const {
        const double now = clock_.position();
        return playingSong() && now >= 0.0 ? now : song_.start();
    }
    /// Whether a fader is being moved by hand while its moves are recorded.
    bool faderHeld(int which) const { return faderHeld_[static_cast<std::size_t>(which)]; }
    /// The place in the song that the faders stand for now, or -1 while they don't follow it.
    double fadersFollow() const { return fadersAt_; }

    TrackManager& tracks() { return tracks_; }
    Song& song() { return song_; }
    Clock& clock() { return clock_; }
    Metronome& metronome() { return metronome_; }

    float sampleRate() const { return sampleRate_; }
    int blockSize() const { return blockSize_; }
    float latencyMs() const { return 1000.f * static_cast<float>(blockSize()) / sampleRate(); }

    /// The selected track's output, for the panel's scope and spectrum.
    RingBuffer<float, kScopeCap>& scope() { return scope_; }
    /// @brief Silence everything that comes out, also the click and a recording that is played. A recording that is being
    /// made still gets the full mix. This isn't part of a setup, so that no piece of music opens in silence.
    void setMuted(bool on) { muted_ = on; }
    bool muted() const { return muted_; }
    /// @brief Say whether somebody takes frames from mixTap(). Until then it stays empty and costs nothing.
    void watchMix(bool on) { mixWatched_ = on; }
    /// The full mix without the click, for the visualizer.
    RingBuffer<MixFrame, kScopeCap>& mixTap() { return mixTap_; }
    /// @brief Return the loudest output sample since the last call.
    float takeOutputPeak() { return peak_.exchange(0.f); }
    /// Share of the available time that rendering takes, 0..1.
    float load() const { return load_; }
    /// The last note-on from any source as (channel << 8 | note), or -1.
    int lastNote() const { return lastNote_; }

private:
    void recordMic(int track, bool on);
    int followCountIn(int frames);
    int untilSongEnds(int frames);
    void followSongRecording(const float* out, int frames);
    void tapMix(const float* out, int frames);
    void followFaders(const BeatSpan& span, int frames);
    bool fadersMove() const;
    void processChunk(float* out, int frames, const MidiEvent* events, int eventCount);

    int collect(const MidiEvent* events, int eventCount, int frames, double blockTime);

    Context ctx_{};
    Clock clock_{};
    Metronome metronome_{};
    Song song_{};
    TrackManager tracks_{};
    Shared<bool> recordingSong_{false};
    // The faders' keyframes.
    std::array<Shared<bool>, kMasterFader + 1> faderHeld_{};
    std::array<float, kMasterFader + 1> faderSeen_{};  // where each fader was after the last block
    std::array<int, kMasterFader + 1> faderRests_{};   // samples until a fader that was moved by hand counts as let go
    Shared<double> fadersAt_{-1.0};
    double fadersStart_ = 0.0;  // where the marker was while the song played
    int faderTail_ = 0;         // samples to wait for the last echo after the song stopped
    unsigned faderChanges_ = 0;
    bool fadersRecorded_ = false;
    int quietFor_ = 0, tailFor_ = 0;  // samples since the recorded song ended
    RingBuffer<MidiEvent, 256> panelMidi_{};
    RingBuffer<MidiEvent, 1024> deviceMidi_{};
    RingBuffer<float, kScopeCap> scope_{};
    RingBuffer<MixFrame, kScopeCap> mixTap_{};
    Shared<bool> mixWatched_{false};
    Shared<bool> muted_{false};
    Smoother outputGain_{};  // fades in and out for muted_
    std::array<MidiEvent, kMaxEvents> events_{};  // this block's messages in time order
    Shared<float> sampleRate_{48000.f};
    Shared<int> blockSize_{256};
    Shared<float> peak_{0.f};
    Shared<float> load_{0.f};
    Shared<int> lastNote_{-1};
    Shared<bool> panic_{false};
    std::atomic<Recorder*> recorder_{nullptr};

    MicInput mic_{};
    LatencyMeter meter_{};
    Shared<float> micDelayMs_{-1.f};
    std::array<float, kMaxBlock> micBlock_{};
    Shared<int> countFor_{-1};    // the track that a count-in was asked for
    Shared<int> countShown_{0};
    int64_t countLeft_ = 0;       // samples
    int countTrack_ = 0;
    double countBeat_ = -1.0;     // where in the count-in the next block begins, or -1
    std::atomic<int> takesMade_{0};
};

}  // namespace synth
