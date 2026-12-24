// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/context.h"
#include "engine/midi_event.h"
#include "fx/compressor.h"
#include "fx/delay.h"
#include "fx/distortion.h"
#include "fx/modulation.h"
#include "modules/amp.h"
#include "modules/envelope.h"
#include "modules/lfo.h"
#include "modules/mixer.h"
#include "modules/noise.h"
#include "modules/oscillator.h"
#include "modules/svf_filter.h"
#include "notes/arpeggiator.h"
#include "notes/held_notes.h"
#include "notes/looper.h"
#include "notes/sequencer.h"

#include <array>
#include <bitset>
#include <cstdint>
#include <limits>
#include <span>

namespace synth {

constexpr int kMaxBlock = 1024;
constexpr int kFxCount = 10;

/// @brief How the voice turns held notes into one sounding note.
class NoteSettings final : public ParamOwner {
public:
    enum Param { PTrigger, PGlide, PBend, PCount };
    NoteSettings();
};

/// @brief How loud the finished sound is, after the effects.
///
/// Amp gain also sets how hard the effects are driven. This one changes nothing but the loudness, so presets
/// can be matched without changing how they sound.
class VoiceOutput final : public ParamOwner {
public:
    enum Param { PLevel, PCount };
    VoiceOutput();
};

/// @brief One complete mono synth with its own note sources, sound and stereo effects.
///
/// The accessors that return modules are for reading and changing parameters, from any thread.
/// Everything else belongs to the thread that renders the voice.
class Voice {
public:
    Voice();
    void prepare(float sampleRate, int maxBlock);
    /// @brief Stop every sound at once. Parameters stay as they are.
    void reset();
    /// @brief Render a block of stereo.
    /// @param events MIDI for this voice, in time order. Each one takes effect at its sampleOffset.
    void process(float* left, float* right, int frames, const Context& ctx, const MidiEvent* events = nullptr,
                 int eventCount = 0);
    /// @brief Act on one MIDI message now.
    void handleMidi(const MidiEvent& ev);
    /// @brief Fade out within 5 ms, then forget every note, echo and reverb tail.
    void silence();
    /// @brief Let go of everything a keyboard holds, and center its controllers.
    ///
    /// For when messages from that keyboard will no longer arrive here. A sequencer keeps playing.
    void letGoOfKeyboard();
    /// @brief Choose where the random generators start, so that voices don't all throw the same dice.
    void seed(uint32_t s);

    Oscillator& osc() { return osc_; }
    Noise& noise() { return noise_; }
    Mixer& mix() { return mix_; }
    FilterBank& filters() { return filters_; }
    Envelope& env() { return env_; }
    Amp& amp() { return amp_; }
    Lfo& lfo1() { return lfo1_; }
    Lfo& lfo2() { return lfo2_; }
    DistortionFx& dist() { return dist_; }
    BitcrusherFx& crush() { return crush_; }
    CompressorFx& comp() { return comp_; }
    EqFx& eq() { return eq_; }
    ChorusFx& chorus() { return chorus_; }
    FlangerFx& flanger() { return flanger_; }
    PhaserFx& phaser() { return phaser_; }
    TremoloFx& tremolo() { return tremolo_; }
    DelayFx& delay() { return delay_; }
    ReverbFx& reverb() { return reverb_; }
    Arpeggiator& arp() { return arp_; }
    Sequencer& seq() { return seq_; }
    VoiceOutput& output() { return output_; }
    /// What was recorded on this voice. It belongs to the setup, not to the preset.
    Looper& looper() { return looper_; }
    NoteSettings& notes() { return notes_; }
    /// The effects in the order the sound passes through them.
    std::array<Effect*, kFxCount> effects() {
        return {&dist_, &crush_, &comp_, &eq_, &chorus_, &flanger_, &phaser_, &tremolo_, &delay_, &reverb_};
    }

    /// @brief Call `fn(name, owner)` for every parameter group, in a fixed order.
    ///
    /// The names are the preset file's keys and part of the plugin's parameter ids, so they never change.
    template <typename Fn>
    void forEachGroup(Fn&& fn) {
        fn("osc", static_cast<ParamOwner&>(osc_));
        fn("noise", static_cast<ParamOwner&>(noise_));
        fn("mix", static_cast<ParamOwner&>(mix_));
        fn("filters", static_cast<ParamOwner&>(filters_));
        fn("env", static_cast<ParamOwner&>(env_));
        fn("amp", static_cast<ParamOwner&>(amp_));
        fn("lfo1", static_cast<ParamOwner&>(lfo1_));
        fn("lfo2", static_cast<ParamOwner&>(lfo2_));
        constexpr const char* names[kFxCount] = {"dist",    "crush",  "comp",    "eq",    "chorus",
                                                 "flanger", "phaser", "tremolo", "delay", "reverb"};
        const auto fx = effects();
        for (std::size_t i = 0; i < fx.size(); ++i) fn(names[i], static_cast<ParamOwner&>(*fx[i]));
        fn("out", static_cast<ParamOwner&>(output_));
        fn("notes", static_cast<ParamOwner&>(notes_));
        fn("arp", static_cast<ParamOwner&>(arp_));
        fn("seq", static_cast<ParamOwner&>(seq_));
    }

    bool active() const { return env_.active(); }
    /// True while a note is held, by a key, the pedal or the sequencer. Audio thread only.
    bool holding() const { return sounding_ >= 0; }
    /// True while the voice still makes sound, tails included.
    bool awake() const { return awake_; }
    /// Loudest output sample of the last block, for the panel's meter.
    float peak() const { return peak_; }
    /// @brief Forget what was played in the last block. Call it before each block.
    void clearPlayed();
    /// @brief The notes, bends and wheel moves of this block, with their sampleOffset, for a recording.
    ///
    /// They are what is heard: the arpeggiator's notes rather than the chord, and the sequencer's and loop's too.
    std::span<const MidiEvent> played() const { return {played_.data(), static_cast<std::size_t>(playedCount_)}; }
    /// @brief Call `fn(event)` for each note that was sounding already before this block, and for moved wheels.
    template <typename Fn>
    void eachPlayedBefore(Fn&& fn) const {
        if (bendBefore_.status) fn(bendBefore_);
        if (wheelBefore_.status) fn(wheelBefore_);
        for (int n = 0; n < 128; ++n)
            if (playingBefore_.test(static_cast<std::size_t>(n))) fn(noteOnEvent(0, n, 100));
    }
    /// The note being played, or -1. For the panel.
    int soundingNote() const { return shownNote_; }

private:
    /// Where a step-based note source is on the beat grid.
    struct StepTrack {
        int64_t next = 0;         // grid step that fires next
        bool counting = false;    // whether `next` was kept up to date in the last block
        double length = 0.0;      // the grid that `next` counts on
        double swing = 0.0;
        double offBeat = kTied;   // when the current note ends
        int note = -1;            // the note it holds now
        uint32_t count = 0;       // steps played since it started
        uint32_t random = 1;
    };
    /// The note lasts until the next step arrives.
    static constexpr double kTied = std::numeric_limits<double>::infinity();

    /// A note of the loop that sounds now.
    struct LoopHeld {
        uint8_t note = 0;
        double offBeat = 0.0;
    };
    /// A key that is being recorded.
    struct Recorded {
        uint8_t note = 0;
        uint8_t velocity = 0;
        double beat = 0.0;
        bool pedal = false;  // the key is up, but the pedal keeps the note
    };

    void resetSound();
    void keyDown(uint8_t note, uint8_t velocity);
    void setHeld(const HeldNotes& now);
    void startNote(int note, int velocity, bool overlapping);
    void stopNote();
    void centerControllers();
    void followSettings();
    bool followBeat(const Context& ctx, int frames);
    void stepSequencer();
    void stepArpeggiator(double beat);
    void stopSequencer();
    void followLoop(const Context& ctx, bool jumped);
    void stepLoop(double beat);
    void stopLoop();
    double nextLoopBeat() const;
    void record(const MidiEvent& ev);
    void recordStep(const MidiEvent& ev);
    void finishRecording(int index);
    void finishAllRecording();
    bool fxRinging() const;
    void note(MidiEvent e);
    void noteStart(int note, int velocity);
    void noteEnds();
    void render(float* left, float* right, int frames, const Context& ctx);
    void renderModulation(int frames, const Context& ctx);

    Oscillator osc_;
    Noise noise_;
    Mixer mix_;
    FilterBank filters_;
    Envelope env_;
    Amp amp_;
    Lfo lfo1_{Lfo::Target::Pitch};
    Lfo lfo2_{Lfo::Target::CutoffAndVolume};
    DistortionFx dist_;
    BitcrusherFx crush_;
    CompressorFx comp_;
    EqFx eq_;
    ChorusFx chorus_;
    FlangerFx flanger_;
    PhaserFx phaser_;
    TremoloFx tremolo_;
    DelayFx delay_;
    ReverbFx reverb_;
    Arpeggiator arp_;
    Sequencer seq_;
    VoiceOutput output_;
    Looper looper_;
    NoteSettings notes_;

    float sr_ = 48000.f;
    HeldNotes held_;
    StepTrack seqTrack_, arpTrack_;
    double expectedBeat_ = kTied;  // where the next block starts if the song just goes on
    uint32_t seed_ = 1;

    std::array<LoopHeld, 16> loopHeld_{};
    int loopHeldCount_ = 0;
    /// The key that filled a step last. How long it is held becomes the step's gate.
    struct StepKey {
        int note = -1;
        int position = 0;
        double beat = 0.0;
    };
    StepKey stepKey_{};
    int64_t skippedStep_ = kNoStep;  // heard live already, because its key came a little early
    static constexpr int64_t kNoStep = std::numeric_limits<int64_t>::min();
    std::array<Recorded, 16> recorded_{};
    int recordedCount_ = 0;
    std::array<double, Looper::kCapacity> notBefore_{};  // when a new loop note may sound for the first time
    double loopBeats_ = 0.0;       // length of the loop now
    double loopDone_ = 0.0;        // everything up to this beat has been played
    double nowBeat_ = 0.0;         // where in the block we are
    int loopGeneration_ = 0;
    bool looping_ = false;
    bool recording_ = false;
    bool seqRunning_ = false;
    bool arpWasOn_ = false;
    bool pedalDown_ = false;
    int sounding_ = -1;
    float pitchBend_ = 0.f;  // -1..1
    float modWheel_ = 1.f;   // full LFO 1 depth until a mod wheel has been moved (spec: MIDI expression)
    bool awake_ = false;
    int quietFrames_ = 0;
    int fadeLeft_ = 0;       // samples left of a silence() fade
    int fadeLength_ = 240;
    Smoother pitchDepth_{}, cutoffDepth_{}, volumeDepth_{}, volumeMod_{}, level_{};
    Shared<float> peak_{0.f};
    Shared<int> shownNote_{-1};

    // For recordings: what this block played, and which notes were told to have started.
    std::array<MidiEvent, 256> played_{};
    int playedCount_ = 0;
    int playedAt_ = 0;  // where in the block we are
    std::bitset<128> playing_{}, playingBefore_{};
    MidiEvent bend_{}, wheel_{}, bendBefore_{}, wheelBefore_{};

    std::array<float, kMaxBlock> buf_{}, noiseBuf_{}, envBuf_{}, lfoBuf_{}, centsBuf_{}, octBuf_{}, volBuf_{};
};

/// @brief Give `to` the same sound as `from`: every setting except the arpeggiator and the sequencer.
///
/// Voices that share out a keyboard's notes must match, or each note of a chord would sound different.
void copySound(Voice& from, Voice& to);

}  // namespace synth
