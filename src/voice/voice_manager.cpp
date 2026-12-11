// SPDX-License-Identifier: GPL-3.0-or-later
#include "voice_manager.h"

#include <algorithm>
#include <future>
#include <vector>

namespace synth {

void VoiceManager::prepare(float sampleRate, int maxBlock) {
    for (int i = 0; i < kMaxVoices; ++i) voices_[static_cast<size_t>(i)].prepare(sampleRate, maxBlock);
    mixer_.reset();
}

void VoiceManager::reset() {
    for (auto& v : voices_) v.reset();
    mixer_.reset();
    rr_ = 0;
    for (int& x : noteVoice_) x = -1;
}

void VoiceManager::setVoiceCount(int n) {
    count_ = std::clamp(n, 1, kMaxVoices);
    if (selected_ >= count_) selected_ = count_ - 1;
}

void VoiceManager::panic() {
    MidiEvent e{};
    e.status = 0xB0;
    e.data1 = 123;
    for (int i = 0; i < kMaxVoices; ++i) {
        e.status = static_cast<uint8_t>(0xB0 | i);
        voices_[static_cast<size_t>(i)].handleMidi(e);
    }
}

int VoiceManager::routeVoice(const MidiEvent& e) {
    if (routing_ == Routing::ByChannel) return std::clamp(static_cast<int>(e.channel()), 0, count_ - 1);
    if (e.isNoteOn()) {
        int i = -1;
        for (int k = 0; k < count_; ++k) {
            const int cand = (rr_ + k) % count_;
            if (!voices_[static_cast<size_t>(cand)].active()) {
                i = cand;
                break;
            }
        }
        if (i < 0) {
            i = rr_ % count_;
        }
        rr_ = (i + 1) % count_;
        noteVoice_[e.data1] = i;
        return i;
    }
    if (e.isNoteOff() && noteVoice_[e.data1] >= 0) return noteVoice_[e.data1];
    return std::clamp(static_cast<int>(e.channel()), 0, count_ - 1);
}

void VoiceManager::process(float* interleavedStereo, int frames, const Context& ctx,
                           const MidiEvent* events, int eventCount) {
    frames = std::min(frames, kMaxBlock);
    for (int i = 0; i < eventCount; ++i) {
        const MidiEvent& e = events[i];
        const int idx = routeVoice(e);
        voices_[static_cast<size_t>(idx)].handleMidi(e);
        if (e.type() == 0xB0 && (e.data1 == 123 || e.data1 == 120)) {
            for (int v = 0; v < kMaxVoices; ++v) voices_[static_cast<size_t>(v)].handleMidi(e);
        }
    }
    auto render = [&](int v) {
        if (v < count_) {
            voices_[static_cast<size_t>(v)].process(left_[static_cast<size_t>(v)].data(),
                                                    right_[static_cast<size_t>(v)].data(), frames, ctx);
        } else {
            left_[static_cast<size_t>(v)].fill(0.f);
            right_[static_cast<size_t>(v)].fill(0.f);
        }
    };
    if (count_ <= 2 || !parallel_) {
        for (int v = 0; v < kMaxVoices; ++v) render(v);
    } else {
        std::vector<std::future<void>> fs;
        fs.reserve(static_cast<size_t>(count_));
        for (int v = 0; v < count_; ++v) {
            fs.push_back(std::async(std::launch::async, [this, v, frames, &ctx] {
                voices_[static_cast<size_t>(v)].process(left_[static_cast<size_t>(v)].data(),
                                                        right_[static_cast<size_t>(v)].data(), frames, ctx);
            }));
        }
        for (int v = count_; v < kMaxVoices; ++v) {
            left_[static_cast<size_t>(v)].fill(0.f);
            right_[static_cast<size_t>(v)].fill(0.f);
        }
        for (auto& f : fs) f.get();
    }
    const float* lp[kMaxVoices];
    const float* rp[kMaxVoices];
    for (int v = 0; v < kMaxVoices; ++v) {
        lp[v] = left_[static_cast<size_t>(v)].data();
        rp[v] = right_[static_cast<size_t>(v)].data();
    }
    mixer_.mix(interleavedStereo, lp, rp, frames, count_);
}

}  // namespace synth
