// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/shared.h"
#include "engine/final_mixer.h"
#include "engine/voice_pool.h"
#include "voice/voice.h"

#include <algorithm>
#include <array>

namespace synth {

/// Most MIDI messages that one block can hold.
constexpr int kMaxEvents = 512;

/// @brief Which voices a note reaches: the one for its MIDI channel, the next free one, all of them at once, or
/// the one that is selected on the panel.
/// Presets store these numbers.
enum class Routing { ByChannel, RoundRobin, Layered, Selected };
constexpr int kRoutingCount = 4;

/// @brief Owns the eight voices: sends them notes, renders them and mixes them.
class VoiceManager {
public:
    VoiceManager();
    void prepare(float sampleRate, int maxBlock);
    void reset();
    /// @brief Render and mix one block.
    /// @param events MIDI in time order.
    /// @param tape   A recording to play along, as interleaved stereo, or nullptr.
    void process(float* interleavedStereo, int frames, const Context& ctx, const MidiEvent* events, int eventCount,
                 const float* tape = nullptr);
    /// @brief Fade every voice out and clear all tails. Audio thread only.
    void silenceAll();

    // Settings, for any thread.
    void setVoiceCount(int n);
    int voiceCount() const { return count_; }
    void setRouting(Routing r) { routing_ = static_cast<int>(r); }
    Routing routing() const { return static_cast<Routing>(routing_.get()); }
    /// @brief Select a voice. The others stop recording steps, because the keys don't go there any more.
    void setSelected(int i) {
        const int now = std::clamp(i, 0, voiceCount() - 1);
        selected_ = now;
        for (int v = 0; v < kMaxVoices; ++v)
            if (v != now) voice(v).seq().setRecording(false);
    }
    int selectedIndex() const { return selected_; }
    /// @brief Start or stop recording into a voice's loop. Voices that share a keyboard record together.
    void setRecording(int voice, bool on);
    /// @brief Start or stop a voice's loop. Voices that share a keyboard loop together.
    void setLooping(int voice, bool on);
    /// Whether one keyboard plays several voices, so that a chord is spread over them.
    bool sharesKeyboard() const { return routing() == Routing::RoundRobin || routing() == Routing::Layered; }
    void setParallel(bool on) { parallel_ = on; }
    /// @brief Limit how many threads prepare() starts. 0 renders everything on the calling thread.
    void limitWorkers(int most) { mostWorkers_ = std::clamp(most, 0, kMaxVoices - 1); }
    bool parallel() const { return parallel_; }

    Voice& voice(int i) { return voices_[static_cast<std::size_t>(std::clamp(i, 0, kMaxVoices - 1))]; }
    Voice& selected() { return voice(selected_); }
    FinalMixer& mixer() { return mixer_; }
    const FinalMixer& mixer() const { return mixer_; }

    /// A voice's last block, before the mixer. Audio thread only.
    const float* left(int v) const { return left_[static_cast<std::size_t>(v)].data(); }
    const float* right(int v) const { return right_[static_cast<std::size_t>(v)].data(); }
    /// The selected voice's last block, for the scope. Audio thread only.
    const float* selectedLeft() const { return left_[static_cast<std::size_t>(selected_.get())].data(); }
    const float* selectedRight() const { return right_[static_cast<std::size_t>(selected_.get())].data(); }

private:
    /// Round robin may add a note-off to every note-on, hence twice.
    static constexpr int kEventsPerVoice = 2 * kMaxEvents;
    struct Inbox {
        std::array<MidiEvent, kEventsPerVoice> events{};
        int count = 0;
    };

    void route(const MidiEvent& e);
    int pickVoice(int note);
    void send(int voice, const MidiEvent& e);
    void sendToAll(const MidiEvent& e);
    void followSettings();

    std::array<Voice, kMaxVoices> voices_;
    std::array<Inbox, kMaxVoices> inbox_{};
    std::array<std::array<float, kMaxBlock>, kMaxVoices> left_{};
    std::array<std::array<float, kMaxBlock>, kMaxVoices> right_{};
    FinalMixer mixer_{};
    VoicePool pool_;
    Shared<int> count_{2};
    Shared<int> selected_{0};
    Shared<int> routing_{0};
    Shared<bool> parallel_{true};
    int mostWorkers_ = kMaxVoices - 1;
    int liveCount_ = 2;                     // voice count and routing that the audio thread last acted on
    Routing liveRouting_ = Routing::ByChannel;
    int liveSelected_ = 0;
    std::array<int, kMaxVoices> noteOf_{};  // round robin: the key each voice plays, or -1
    std::array<uint32_t, kMaxVoices> age_{};
    uint32_t clock_ = 0;
};

}  // namespace synth
