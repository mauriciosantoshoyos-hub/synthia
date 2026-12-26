// SPDX-License-Identifier: GPL-3.0-or-later
#include "voice/voice_manager.h"

#include <algorithm>
#include <thread>

namespace synth {

VoiceManager::VoiceManager() {
    for (int v = 0; v < kMaxVoices; ++v) voice(v).seed(22222u + 7919u * static_cast<uint32_t>(v));
    noteOf_.fill(-1);
}

void VoiceManager::prepare(float sampleRate, int maxBlock) {
    for (Voice& v : voices_) v.prepare(sampleRate, maxBlock);
    mixer_.prepare(sampleRate);
    const int cores = static_cast<int>(std::thread::hardware_concurrency());
    const int workers = std::clamp(cores - 1, 0, mostWorkers_);
    if (pool_.workers() != workers) pool_.start(workers);
    reset();
}

void VoiceManager::reset() {
    for (Voice& v : voices_) v.reset();
    for (Inbox& b : inbox_) b.count = 0;
    mixer_.reset();
    noteOf_.fill(-1);
    age_.fill(0);
    clock_ = 0;
    liveCount_ = count_;
    liveRouting_ = routing();
    liveSelected_ = selected_;
}

void VoiceManager::setVoiceCount(int n) {
    count_ = std::clamp(n, 1, kMaxVoices);
    if (selected_ >= count_) selected_ = count_ - 1;
}

void VoiceManager::setRecording(int v, bool on) {
    for (int i = 0; i < voiceCount(); ++i) {
        if (i != v && !sharesKeyboard()) continue;
        voice(i).looper().setParam(Looper::PRecord, on ? 1.f : 0.f);
        if (on && voice(i).looper().filling()) voice(i).looper().setParam(Looper::POn, 1.f);
    }
}

void VoiceManager::setLooping(int v, bool on) {
    for (int i = 0; i < voiceCount(); ++i)
        if (i == v || sharesKeyboard()) voice(i).looper().setParam(Looper::POn, on ? 1.f : 0.f);
}

void VoiceManager::silenceAll() {
    for (Voice& v : voices_) v.silence();
    noteOf_.fill(-1);
}

void VoiceManager::send(int voice, const MidiEvent& e) {
    if (voice >= liveCount_) {
        // A switched-off voice plays no notes, but must know where the wheels and pedal are when it comes back.
        if (!e.isNoteOn()) voices_[static_cast<std::size_t>(voice)].handleMidi(e);
        return;
    }
    Inbox& box = inbox_[static_cast<std::size_t>(voice)];
    if (box.count < kEventsPerVoice) box.events[static_cast<std::size_t>(box.count++)] = e;
}

void VoiceManager::sendToAll(const MidiEvent& e) {
    for (int v = 0; v < kMaxVoices; ++v) send(v, e);
}

/// Choose a voice for a new round-robin note: one that is silent, else one that is only releasing, else
/// one that only the pedal holds, else one whose key is down. Among equals, the oldest note gives way
/// (spec: Voice manager).
int VoiceManager::pickVoice(int note) {
    const auto busyness = [&](int v) {
        const std::size_t k = static_cast<std::size_t>(v);
        if (noteOf_[k] >= 0) return 3;
        if (voices_[k].holding()) return 2;
        return voices_[k].active() ? 1 : 0;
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

void VoiceManager::route(const MidiEvent& e) {
    if (liveRouting_ == Routing::ByChannel) {
        if (e.channel() < kMaxVoices) send(e.channel(), e);
        return;
    }
    if (liveRouting_ == Routing::Selected) {
        // Letting go reaches every voice: another one may have been selected since the key went down.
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
        send(pickVoice(e.data1), e);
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

/// Act on a voice count or routing that changed since the last block.
void VoiceManager::followSettings() {
    const int count = count_;
    // Voices that were just switched off fade out and keep rendering until they are quiet.
    for (int v = count; v < liveCount_; ++v) {
        voice(v).silence();
        noteOf_[static_cast<std::size_t>(v)] = -1;
    }
    liveCount_ = count;
    if (selected_ != liveSelected_) {
        // The wheel follows to the new voice. The old one must not stay bent.
        if (liveRouting_ == Routing::Selected) voice(liveSelected_).handleMidi(MidiEvent{0xE0, 0, 64});
        liveSelected_ = selected_;
    }
    // Who records steps wants all keys to go there, whatever the channel or the order of voices.
    const Routing wanted = voice(liveSelected_).seq().recording() ? Routing::Selected : routing();
    if (wanted == liveRouting_) return;
    // The note-off of a key that is down now would go to another voice, and its note would never end.
    liveRouting_ = wanted;
    for (Voice& v : voices_) v.letGoOfKeyboard();
    noteOf_.fill(-1);
}

void VoiceManager::process(float* interleavedStereo, int frames, const Context& ctx, const MidiEvent* events,
                           int eventCount, const float* tape) {
    frames = std::min(frames, kMaxBlock);
    for (Voice& v : voices_) v.clearPlayed();
    followSettings();
    const int count = liveCount_;

    for (Inbox& b : inbox_) b.count = 0;
    for (int i = 0; i < eventCount; ++i) route(events[i]);

    std::array<int, kMaxVoices> work{};
    int working = 0, sounding = 0;
    for (int v = 0; v < kMaxVoices; ++v) {
        const std::size_t k = static_cast<std::size_t>(v);
        if (v < count || voices_[k].awake()) {
            work[static_cast<std::size_t>(working++)] = v;
            // A track costs about as much for its effects as for each of its notes.
            if (voices_[k].awake() || inbox_[k].count > 0) sounding += 1 + voices_[k].activeNotes() / 2;
        } else {
            left_[k].fill(0.f);
            right_[k].fill(0.f);
        }
    }

    Context idle = ctx;  // switched-off voices must not start new sequencer steps
    idle.playing = false;
    auto render = [&](int i) {
        const int v = work[static_cast<std::size_t>(i)];
        const std::size_t k = static_cast<std::size_t>(v);
        const Inbox& box = inbox_[k];
        voices_[k].process(left_[k].data(), right_[k].data(), frames, v < count ? ctx : idle, box.events.data(),
                           box.count);
    };
    // Waking threads costs more than it saves for one or two voices.
    if (sounding > 2 && working > 1 && parallel_ && pool_.workers() > 0) pool_.run(working, render);
    else
        for (int i = 0; i < working; ++i) render(i);

    const float* lp[kMaxVoices];
    const float* rp[kMaxVoices];
    for (int v = 0; v < kMaxVoices; ++v) {
        lp[v] = left_[static_cast<std::size_t>(v)].data();
        rp[v] = right_[static_cast<std::size_t>(v)].data();
    }
    mixer_.mix(interleavedStereo, lp, rp, frames, kMaxVoices, count, tape);
}

}  // namespace synth
