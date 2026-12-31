// SPDX-License-Identifier: GPL-3.0-or-later
#include "track/track_manager.h"

#include <algorithm>
#include <thread>

namespace synth {

TrackManager::TrackManager() {
    for (int v = 0; v < kMaxTracks; ++v) {
        track(v).seed(22222u + 7919u * static_cast<uint32_t>(v));
        track(v).label().color = kTrackColors[static_cast<std::size_t>(v)];
    }
    noteOf_.fill(-1);
}

void TrackManager::prepare(float sampleRate, int maxBlock) {
    for (Track& v : tracks_) v.prepare(sampleRate, maxBlock);
    mixer_.prepare(sampleRate);
    const int cores = static_cast<int>(std::thread::hardware_concurrency());
    const int workers = std::clamp(cores - 1, 0, mostWorkers_);
    if (pool_.workers() != workers) pool_.start(workers);
    reset();
}

void TrackManager::reset() {
    for (Track& v : tracks_) v.reset();
    for (Inbox& b : inbox_) b.count = 0;
    mixer_.reset();
    noteOf_.fill(-1);
    age_.fill(0);
    clock_ = 0;
    liveCount_ = count_;
    liveRouting_ = routing();
    liveSelected_ = selected_;
}

void TrackManager::setTrackCount(int n) {
    count_ = std::clamp(n, 1, kMaxTracks);
    if (selected_ >= count_) selected_ = count_ - 1;
}

void TrackManager::setRecording(int v, bool on) {
    for (int i = 0; i < trackCount(); ++i) {
        if (i != v && (!sharesKeyboard() || track(i).mic().on() || track(v).mic().on())) continue;
        track(i).looper().setParam(Looper::PRecord, on ? 1.f : 0.f);
        if (on && track(i).looper().filling()) track(i).looper().setParam(Looper::POn, 1.f);
    }
}

void TrackManager::setLooping(int v, bool on) {
    for (int i = 0; i < trackCount(); ++i)
        if (i == v || sharesKeyboard()) track(i).looper().setParam(Looper::POn, on ? 1.f : 0.f);
}

void TrackManager::silenceAll() {
    for (Track& v : tracks_) v.silence();
    noteOf_.fill(-1);
}

void TrackManager::send(int track, const MidiEvent& e) {
    if (track >= liveCount_) {
        // A switched-off track plays no notes, but must know where the wheels and pedal are when it comes back.
        if (!e.isNoteOn()) tracks_[static_cast<std::size_t>(track)].handleMidi(e);
        return;
    }
    Inbox& box = inbox_[static_cast<std::size_t>(track)];
    if (box.count < kEventsPerTrack) box.events[static_cast<std::size_t>(box.count++)] = e;
}

void TrackManager::sendToAll(const MidiEvent& e) {
    for (int v = 0; v < kMaxTracks; ++v) send(v, e);
}

/// Choose a track for a new round-robin note: one that is silent, else one that is only releasing, else
/// one that only the pedal holds, else one whose key is down. Among equals, the oldest note gives way
/// (spec: Track manager).
int TrackManager::pickTrack(int note) {
    const auto busyness = [&](int v) {
        const std::size_t k = static_cast<std::size_t>(v);
        if (tracks_[k].mic().on()) return 9;  // it plays no notes
        if (noteOf_[k] >= 0) return 3;
        if (tracks_[k].holding()) return 2;
        return tracks_[k].active() ? 1 : 0;
    };
    int best = 0;
    for (int v = 1; v < liveCount_; ++v) {
        const int a = busyness(v), b = busyness(best);
        if (a < b || (a == b && age_[static_cast<std::size_t>(v)] < age_[static_cast<std::size_t>(best)])) best = v;
    }
    const std::size_t k = static_cast<std::size_t>(best);
    if (noteOf_[k] >= 0) send(best, noteOffEvent(0, noteOf_[k]));
    noteOf_[k] = note;
    age_[k] = ++clock_;
    return best;
}

void TrackManager::route(const MidiEvent& e) {
    if (liveRouting_ == Routing::ByChannel) {
        if (e.channel() < kMaxTracks) send(e.channel(), e);
        return;
    }
    if (liveRouting_ == Routing::Selected) {
        // Letting go reaches every track: another one may have been selected since the key went down.
        const bool letsGo = e.isNoteOff() || e.isSilence() || e.isControl(121) || (e.isControl(64) && e.data2 < 64);
        if (letsGo) sendToAll(e);
        else send(liveSelected_, e);
        return;
    }
    if (liveRouting_ == Routing::Layered) {
        sendToAll(e);
        return;
    }
    if (e.isSilence()) noteOf_.fill(-1);
    if (e.isNoteOn()) {
        send(pickTrack(e.data1), e);
    } else if (e.isNoteOff()) {
        for (int v = 0; v < liveCount_; ++v) {
            if (noteOf_[static_cast<std::size_t>(v)] != e.data1) continue;
            noteOf_[static_cast<std::size_t>(v)] = -1;
            send(v, e);
        }
    } else {
        sendToAll(e);  // bend, wheel and pedal act on the whole keyboard
    }
}

/// Act on a track count or routing that changed since the last block.
void TrackManager::followSettings() {
    const int count = count_;
    // Tracks that were just switched off fade out and keep rendering until they are quiet.
    for (int v = count; v < liveCount_; ++v) {
        track(v).silence();
        noteOf_[static_cast<std::size_t>(v)] = -1;
    }
    liveCount_ = count;
    if (selected_ != liveSelected_) {
        // The wheel follows to the new track. The old one must not stay bent.
        if (liveRouting_ == Routing::Selected) track(liveSelected_).handleMidi(MidiEvent{0xE0, 0, 64});
        liveSelected_ = selected_;
    }
    // Who records steps wants all keys to go there, whatever the channel or the order of tracks.
    const Routing wanted = track(liveSelected_).seq().recording() ? Routing::Selected : routing();
    if (wanted == liveRouting_) return;
    // The note-off of a key that is down now would go to another track, and its note would never end.
    liveRouting_ = wanted;
    for (Track& v : tracks_) v.letGoOfKeyboard();
    noteOf_.fill(-1);
}

void TrackManager::process(float* interleavedStereo, int frames, const Context& ctx, const MidiEvent* events,
                           int eventCount, const float* tape) {
    frames = std::min(frames, kMaxBlock);
    for (Track& v : tracks_) {
        v.clearPlayed();
        v.mic().takes().tick(frames);  // also for tracks that just stopped playing takes
    }
    followSettings();
    const int count = liveCount_;

    for (Inbox& b : inbox_) b.count = 0;
    for (int i = 0; i < eventCount; ++i) route(events[i]);

    std::array<int, kMaxTracks> work{};
    int working = 0, sounding = 0;
    for (int v = 0; v < kMaxTracks; ++v) {
        const std::size_t k = static_cast<std::size_t>(v);
        if (v < count || tracks_[k].awake()) {
            work[static_cast<std::size_t>(working++)] = v;
            // A track costs about as much for its effects as for each of its notes.
            if (tracks_[k].awake() || inbox_[k].count > 0) sounding += 1 + tracks_[k].activeNotes() / 2;
        } else {
            left_[k].fill(0.f);
            right_[k].fill(0.f);
        }
    }

    Context idle = ctx;  // switched-off tracks must not start new sequencer steps
    idle.playing = false;
    auto render = [&](int i) {
        const int v = work[static_cast<std::size_t>(i)];
        const std::size_t k = static_cast<std::size_t>(v);
        const Inbox& box = inbox_[k];
        tracks_[k].process(left_[k].data(), right_[k].data(), frames, v < count ? ctx : idle, box.events.data(),
                           box.count);
    };
    // Waking threads costs more than it saves for one or two tracks.
    if (sounding > 2 && working > 1 && parallel_ && pool_.workers() > 0) pool_.run(working, render);
    else
        for (int i = 0; i < working; ++i) render(i);

    const float* lp[kMaxTracks];
    const float* rp[kMaxTracks];
    for (int v = 0; v < kMaxTracks; ++v) {
        lp[v] = left_[static_cast<std::size_t>(v)].data();
        rp[v] = right_[static_cast<std::size_t>(v)].data();
    }
    mixer_.mix(interleavedStereo, lp, rp, frames, kMaxTracks, count, tape);
}

}  // namespace synth
