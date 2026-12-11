// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/final_mixer.h"
#include "voice.h"

#include <algorithm>
#include <array>

namespace synth {

enum class Routing { ByChannel, RoundRobin };

class VoiceManager {
public:
    void prepare(float sampleRate, int maxBlock);
    void reset();
    void process(float* interleavedStereo, int frames, const Context& ctx, const MidiEvent* events,
                 int eventCount);
    void setVoiceCount(int n);
    int voiceCount() const { return count_; }
    void setRouting(Routing r) { routing_ = r; }
    Routing routing() const { return routing_; }
    Voice& voice(int i) { return voices_[static_cast<size_t>(clampf(static_cast<float>(i), 0.f, 7.f))]; }
    const Voice& voice(int i) const { return voices_[static_cast<size_t>(i)]; }
    Voice& selected() { return voices_[static_cast<size_t>(selected_)]; }
    void setSelected(int i) { selected_ = std::max(0, std::min(i, count_ - 1)); }
    int selectedIndex() const { return selected_; }
    void setParallel(bool on) { parallel_ = on; }
    bool parallel() const { return parallel_; }
    FinalMixer& mixer() { return mixer_; }
    const FinalMixer& mixer() const { return mixer_; }
    void panic();

private:
    int routeVoice(const MidiEvent& e);
    std::array<Voice, kMaxVoices> voices_{};
    std::array<std::array<float, kMaxBlock>, kMaxVoices> left_{};
    std::array<std::array<float, kMaxBlock>, kMaxVoices> right_{};
    FinalMixer mixer_{};
    int count_ = 2;
    int selected_ = 0;
    Routing routing_ = Routing::ByChannel;
    int rr_ = 0;
    int noteVoice_[128]{};
    bool parallel_ = true;
};

}  // namespace synth
