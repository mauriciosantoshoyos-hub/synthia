// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/audio_engine.h"

#include "core/denormals.h"
#include "core/dsp.h"
#include "tape/recorder.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace synth {
namespace {

/// Place an event that arrived at `time` inside the block. Every event waits one block, so the
/// gaps between notes stay exact instead of snapping to block edges.
int liveOffset(double time, double blockTime, int frames, float sampleRate) {
    if (time <= 0.0 || blockTime <= 0.0) return 0;
    const double early = (blockTime - time) * static_cast<double>(sampleRate);
    return static_cast<int>(std::clamp(static_cast<double>(frames) - early, 0.0, static_cast<double>(frames - 1)));
}

}  // namespace

AudioEngine::AudioEngine() {
    for (int t = 0; t < kMaxTracks; ++t) tracks_.track(t).setLane(&song_.lane(t));
}

void AudioEngine::prepare(float sampleRate, int blockSize) {
    sampleRate_ = sampleRate;
    blockSize_ = std::clamp(blockSize, 16, 8192);
    ctx_.setSampleRate(sampleRate);
    ctx_.blockSize = blockSize_;
    tracks_.prepare(sampleRate, kMaxBlock);
    if (Recorder* r = recorder_) r->prepare(sampleRate);
    mic_.prepare(blockSize_);
    outputGain_.prepare(sampleRate);
    reset();
}

void AudioEngine::reset() {
    tracks_.reset();
    clock_.reset();
    panelMidi_.clear();
    deviceMidi_.clear();
    scope_.clear();
    outputGain_.reset();
    peak_ = 0.f;
    load_ = 0.f;
    panic_ = false;
    countFor_ = -1;
    countShown_ = 0;
    countLeft_ = 0;
}

/// Gather this block's messages from the host, the panel and the MIDI devices into events_, in time order.
/// Returns how many there are.
int AudioEngine::collect(const MidiEvent* events, int eventCount, int frames, double blockTime) {
    int n = 0;
    const auto at = [&](int i) -> MidiEvent& { return events_[static_cast<std::size_t>(i)]; };
    const auto add = [&](MidiEvent e, int offset) {
        if (!matters(e)) return;
        if (n == kMaxEvents) {
            // Too much for one block. A wheel movement can go, but a lost note-off would leave a note hanging.
            const auto last = std::find_if(events_.rbegin(), events_.rend(), [](const MidiEvent& x) { return x.isContinuous(); });
            if (e.isContinuous() || last == events_.rend()) return;
            std::move(last.base(), events_.end(), last.base() - 1);
            --n;
        }
        e.sampleOffset = std::clamp(offset, 0, frames - 1);
        if (e.isNoteOn()) lastNote_ = (e.channel() << 8) | e.data1;
        // Insert in time order; events that share a moment keep their order.
        int i = n++;
        for (; i > 0 && at(i - 1).sampleOffset > e.sampleOffset; --i) at(i) = at(i - 1);
        at(i) = e;
    };
    for (int i = 0; events && i < eventCount; ++i) add(events[i], events[i].sampleOffset);
    MidiEvent e{};
    while (n < kMaxEvents && panelMidi_.pop(e)) add(e, liveOffset(e.time, blockTime, frames, ctx_.sampleRate));
    while (n < kMaxEvents && deviceMidi_.pop(e)) add(e, liveOffset(e.time, blockTime, frames, ctx_.sampleRate));
    return n;
}

void AudioEngine::process(float* out, int frames, const MidiEvent* events, int eventCount, double blockTime) {
    if (!out || frames <= 0) return;
    const auto began = std::chrono::steady_clock::now();
    const ScopedNoDenormals noDenormals;
    if (panic_.exchange(false)) {
        tracks_.silenceAll();
        countFor_ = -1;
        countLeft_ = 0;
    }

    const int n = collect(events, eventCount, frames, blockTime);
    int first = 0;
    for (int start = 0, size = 0; start < frames; start += size) {
        // Faders move once per block, so moving ones need short blocks.
        size = std::min(fadersMove() ? 128 : kMaxBlock, frames - start);
        const int counted = followCountIn(size);
        size = counted > 0 ? counted : untilSongEnds(size);
        int last = first;
        for (; last < n && events_[static_cast<std::size_t>(last)].sampleOffset < start + size; ++last)
            events_[static_cast<std::size_t>(last)].sampleOffset -= start;
        processChunk(out + start * 2, size, events_.data() + first, last - first);
        first = last;
        if (counted > 0 && (countLeft_ -= counted) == 0) clock_.setPlaying(true);
    }

    const std::chrono::duration<float> took = std::chrono::steady_clock::now() - began;
    const float share = took.count() * ctx_.sampleRate / static_cast<float>(frames);
    load_ = load_ + (share > load_ ? 0.3f : 0.02f) * (share - load_);
}

void AudioEngine::recordMic(int number, bool on) {
    Track& track = tracks_.track(number);
    if (!on) {
        tracks_.setRecording(number, false);
        return;
    }
    // One recording at a time: there is one microphone, and everybody else has to be heard.
    for (int v = 0; v < kMaxTracks; ++v)
        if (tracks_.track(v).mic().on()) tracks_.track(v).looper().setParam(Looper::PRecord, 0.f);
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    const int slot = track.looper().slot();
    track.mic().begin(slot, track.looper().beats(), sampleRate_, clock_.bpm(),
                      recordingName(now, "take") + "-" + std::to_string(number + 1) + loopName(slot) + std::to_string(++takesMade_));
    tracks_.setRecording(number, true);
    if (!clock_.playing()) countFor_ = number;
}

/// Count a bar before a recording begins, and then start the transport. Returns how many of the next `frames`
/// samples belong to that, or 0. countBeat_ says where in the bar they are.
int AudioEngine::followCountIn(int frames) {
    const double perBeat = 60.0 * static_cast<double>(ctx_.sampleRate) / static_cast<double>(clock_.bpm());
    if (const int asked = countFor_.exchange(-1); asked >= 0) {
        countLeft_ = std::llround(4.0 * perBeat);
        countTrack_ = asked;
    }
    // Play starts at once, and a second press on Rec calls it off.
    if (clock_.playing() || !tracks_.track(countTrack_).looper().recording()) countLeft_ = 0;
    countShown_ = static_cast<int>(std::ceil(static_cast<double>(countLeft_) / perBeat - 1.0e-9));
    countBeat_ = countLeft_ > 0 ? 4.0 - static_cast<double>(countLeft_) / perBeat : -1.0;
    return static_cast<int>(std::min<int64_t>(frames, countLeft_));
}

void AudioEngine::recordSong(bool on) {
    Recorder* const r = recorder_;
    if (!r) return;
    recordingSong_ = false;
    clock_.setPlaying(false);
    r->recordMix(on);
    if (!on) return;
    song_.setOn(true);
    recordingSong_ = true;
    clock_.playFrom(0.0);
}

void AudioEngine::playSequencer(int track, bool on) {
    Track& own = tracks_.track(track);
    if (on) {
        bool joins = false;
        for (int v = 0; clock_.playing() && !song_.on() && v < tracks_.trackCount(); ++v)
            joins = joins || tracks_.track(v).loopRuns() || (v != track && tracks_.track(v).sequencerRuns());
        song_.setOn(false);
        for (int v = 0; v < tracks_.trackCount() && !joins; ++v) {
            tracks_.track(v).letLoopWait(true);
            tracks_.track(v).letSequencerWait(true);
        }
        own.seq().setParam(Sequencer::POn, 1.f);
        own.letSequencerWait(false);
        if (!joins) clock_.restart();
        return;
    }
    if (!playingSequencer(track)) return;
    own.letSequencerWait(true);
    bool others = metronome_.on();
    for (int v = 0; v < tracks_.trackCount(); ++v)
        others = others || tracks_.track(v).loopRuns() || tracks_.track(v).sequencerRuns() || tracks_.track(v).looper().recording();
    if (!others) clock_.setPlaying(false);
}

void AudioEngine::playSong(bool on) {
    if (on) {
        const double end = 4.0 * song_.end(tracks_.trackCount());
        song_.setOn(true);
        clock_.playFrom(song_.start() < end ? song_.start() : 0.0);
        return;
    }
    if (!playingSong()) return;
    song_.setStart(songPlace());
    clock_.setPlaying(false);
}

void AudioEngine::stopSong() {
    if (clock_.playing()) clock_.setPlaying(false);
    else song_.setStart(0.0);
}

void AudioEngine::seekSong(double beat) {
    if (recordingSong_) return;  // the file is meant to hold the song as it is
    song_.setStart(beat);
    if (playingSong()) clock_.playFrom(song_.start());
}

/// Whether any fader has keyframes that count now.
bool AudioEngine::fadersMove() const {
    if (!playingSong()) return false;
    for (int i = 0; i <= kMasterFader; ++i)
        if (!song_.fader(i).empty()) return true;
    return false;
}

/// Put the faders where their keyframes want them. While the song stands still, that happens only when something
/// changed, so a fader can be moved by hand before its keyframe is made.
void AudioEngine::followFaders(const BeatSpan& span, int frames) {
    if (!song_.on()) {
        fadersAt_ = -1.0;
        fadersRecorded_ = false;
        for (Shared<bool>& held : faderHeld_) held = false;
        return;
    }
    const bool playing = clock_.playing();
    const double at = playing ? span.start : song_.start();
    unsigned changes = 0;
    for (int i = 0; i <= kMasterFader; ++i) changes += song_.fader(i).changes();
    FinalMixer& mix = tracks_.mixer();
    const bool records = playing && song_.recordsFaders();
    if (playing) {
        fadersStart_ = song_.start();
        faderTail_ = static_cast<int>(20.f * ctx_.sampleRate);
    } else if (faderTail_ > 0) {
        // The song is over, but its echoes aren't. Faders that faded them out must not go up again before they are gone.
        bool quiet = true;
        for (int v = 0; v < kMaxTracks; ++v) quiet = quiet && tracks_.track(v).peak() < 1.0e-4f;
        faderTail_ = quiet || song_.start() != fadersStart_ || changes != faderChanges_ ? 0 : faderTail_ - frames;
        if (faderTail_ > 0) return;
    }
    if (!playing && at == fadersAt_ && changes == faderChanges_) {
        fadersRecorded_ = false;
        for (Shared<bool>& held : faderHeld_) held = false;
        return;
    }
    for (int i = 0; i <= kMasterFader; ++i) {
        const std::size_t k = static_cast<std::size_t>(i);
        const std::optional<float> wanted = song_.fader(i).at(at);
        if (records) {
            const float now = mix.faderDb(i);
            if (!fadersRecorded_) {
                faderSeen_[k] = now;
                faderRests_[k] = 0;
            }
            // Somebody has a hand on it. It counts as let go when it stood still for a while.
            if (now != faderSeen_[k]) faderRests_[k] = static_cast<int>(0.6f * ctx_.sampleRate);
            else faderRests_[k] = std::max(0, faderRests_[k] - frames);
            faderSeen_[k] = now;
            faderHeld_[k] = faderRests_[k] > 0;
            if (faderRests_[k] > 0 || !wanted) continue;
            if (const float was = mix.exchangeFaderDb(i, *wanted); was != now) mix.setFaderDb(i, was);  // moved at this very moment
            else faderSeen_[k] = mix.faderDb(i);
        } else {
            faderHeld_[k] = false;
            if (wanted) mix.setFaderDb(i, *wanted);
        }
    }
    fadersRecorded_ = records;
    faderChanges_ = changes;
    fadersAt_ = at;
}

/// At the end of the song, stop or start over. Returns how much of the next `frames` samples still belongs to it.
int AudioEngine::untilSongEnds(int frames) {
    const double end = 4.0 * song_.end(tracks_.trackCount());
    const double start = song_.start();
    clock_.setStart(song_.on() && start < end ? start : 0.0);
    if (!song_.on() || end <= 0.0 || !clock_.goesOn() || clock_.bpm() <= 0.f) return frames;
    const double left = (end - clock_.beat()) * 60.0 * static_cast<double>(ctx_.sampleRate) / static_cast<double>(clock_.bpm());
    if (left >= 0.5) return static_cast<int>(std::min(static_cast<double>(frames), std::ceil(left)));
    if (song_.repeats() && !recordingSong_) clock_.jumpTo(0.0);
    else clock_.setPlaying(false);
    return frames;
}

/// Let a recording of the song run on until the last echo is gone.
void AudioEngine::followSongRecording(const float* out, int frames) {
    Recorder* const r = recorder_.load(std::memory_order_acquire);
    if (!recordingSong_) return;
    if (!r || !r->recordingMix()) {
        recordingSong_ = false;
        return;
    }
    if (clock_.playing()) {
        quietFor_ = tailFor_ = 0;
        return;
    }
    float loudest = 0.f;
    for (int i = 0; i < 2 * frames; ++i) loudest = std::max(loudest, std::fabs(out[i]));
    quietFor_ = loudest < 3.0e-4f ? quietFor_ + frames : 0;
    tailFor_ += frames;
    if (static_cast<float>(quietFor_) < 0.3f * ctx_.sampleRate && static_cast<float>(tailFor_) < 20.f * ctx_.sampleRate) return;
    r->recordMix(false);
    recordingSong_ = false;
}

/// Hand the block to the visualizer. When nobody takes it, the queue is full and the rest is dropped.
void AudioEngine::tapMix(const float* out, int frames) {
    for (int i = 0; i < frames; ++i) {
        MixFrame f{{out[2 * i], out[2 * i + 1]}, {}};
        for (int v = 0; v < kMaxTracks; ++v) f.tracks[static_cast<std::size_t>(v)] = {tracks_.left(v)[i], tracks_.right(v)[i]};
        if (!mixTap_.push(f)) return;
    }
}

void AudioEngine::processChunk(float* out, int frames, const MidiEvent* events, int eventCount) {
    const BeatSpan span = clock_.advance(frames, ctx_.sampleRate);
    followFaders(span, frames);
    ctx_.bpm = clock_.bpm();
    ctx_.playing = clock_.playing();
    ctx_.restarted = span.restarted;
    ctx_.song = song_.on();
    ctx_.beatStart = span.start;
    ctx_.beatsPerSample = span.perSample;
    const bool listens = tracks_.wantsMic() || meter_.running();
    if (listens) mic_.pull(micBlock_.data(), frames);
    ctx_.mic = listens ? micBlock_.data() : nullptr;
    ctx_.micDelay = micDelay();
    Recorder* const recorder = recorder_.load(std::memory_order_acquire);
    tracks_.process(out, frames, ctx_, events, eventCount, recorder ? recorder->playBlock(frames) : nullptr);
    if (recorder) recorder->recordBlock(out, frames, ctx_.bpm, tracks_);  // without the click
    if (mixWatched_) tapMix(out, frames);
    followSongRecording(out, frames);
    if (countBeat_ >= 0.0) {
        Context bar = ctx_;
        bar.playing = true;
        bar.beatStart = countBeat_;
        metronome_.count(out, frames, bar);
    } else {
        metronome_.process(out, frames, ctx_);
    }
    outputGain_.set(muted_ ? 0.f : 1.f);
    if (outputGain_.current != 1.f || !outputGain_.settled())
        for (int i = 0; i < frames; ++i) {
            const float g = outputGain_.next();
            out[2 * i] *= g;
            out[2 * i + 1] *= g;
        }
    if (listens) meter_.process(out, micBlock_.data(), frames, ctx_.sampleRate);

    float peak = peak_;
    for (int i = 0; i < frames * 2; ++i) peak = std::max(peak, std::fabs(out[i]));
    peak_ = peak;
    const float* l = tracks_.selectedLeft();
    const float* r = tracks_.selectedRight();
    for (int i = 0; i < frames; ++i) scope_.push(0.5f * (l[i] + r[i]));
}

}  // namespace synth
