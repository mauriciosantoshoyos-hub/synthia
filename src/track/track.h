// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/context.h"
#include "engine/midi_event.h"
#include "fx/compressor.h"
#include "fx/delay.h"
#include "fx/distortion.h"
#include "fx/modulation.h"
#include "mic/mic_part.h"
#include "modules/lfo.h"
#include "notes/arpeggiator.h"
#include "notes/held_notes.h"
#include "notes/looper.h"
#include "notes/song.h"
#include "notes/sequencer.h"
#include "track/note_copy.h"
#include "track/track_color.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>

namespace synth {

constexpr int kMaxBlock = 1024;
constexpr int kFxCount = 10;

/// @brief How the track turns held notes into sounding ones, and how many of them it plays at once.
class NoteSettings final : public ParamOwner {
public:
    enum Param { PTrigger, PGlide, PBend, PNotes, PCount };
    NoteSettings();
};

/// @brief How loud the finished sound is, after the effects.
///
/// Amp gain also sets how hard the effects are driven. This one changes nothing but the loudness, so presets
/// can be matched without changing how they sound.
class TrackOutput final : public ParamOwner {
public:
    enum Param { PLevel, PCount };
    TrackOutput();
};

/// @brief What the user calls a track and wrote down about it, and its color. It has no effect on the sound.
struct TrackLabel {
    /// The most bytes that each can have. Letters with accents take two or more.
    static constexpr std::size_t kNameMost = 60, kRemarkMost = 300;
    std::string name{};    // empty while the user hasn't given one
    std::string remark{};  // "note" in the panel; in the code, notes are what a track plays
    std::optional<Rgb> color{};  // every track has one, except for a moment while it is loaded
};

/// @brief One complete synth with its own note sources, sound and stereo effects.
///
/// It plays one note at a time, or up to kMaxNotes. Each note has a copy of everything from the oscillator to
/// the amp; the LFOs and the effects are there once and work on all notes together.
///
/// The accessors that return modules are for reading and changing parameters, from any thread.
/// Everything else belongs to the thread that renders the track.
class Track {
public:
    Track();
    void prepare(float sampleRate, int maxBlock);
    /// @brief Stop every sound at once. Parameters stay as they are.
    void reset();
    /// @brief Render a block of stereo.
    /// @param events MIDI for this track, in time order. Each one takes effect at its sampleOffset.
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
    /// @brief Choose where the random generators start, so that tracks don't all throw the same dice.
    void seed(uint32_t s);
    /// @brief Say where this track finds its part of the song. The lane must outlive the track.
    void setLane(const SongLane* lane) { lane_ = lane; }

    // These six are there once per note. The first copy has the knobs.
    Oscillator& osc() { return copies_[0].osc; }
    Noise& noise() { return copies_[0].noise; }
    Mixer& mix() { return copies_[0].mix; }
    FilterBank& filters() { return copies_[0].filters; }
    Envelope& env() { return copies_[0].env; }
    Amp& amp() { return copies_[0].amp; }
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
    TrackOutput& output() { return output_; }
    /// What was recorded on this track. It belongs to the setup, not to the preset.
    Looper& looper() { return looper_; }
    /// The microphone, for tracks whose sound comes from there and not from the oscillator.
    MicPart& mic() { return mic_; }
    const MicPart& mic() const { return mic_; }
    /// @brief The user's own words about the track. Only the thread of the panel may use them.
    TrackLabel& label() { return label_; }
    const TrackLabel& label() const { return label_; }
    // When one sequencer is started alone, everything else that is switched on waits for the Play that starts it all.
    // The transport's next stop ends the waiting.
    /// @brief Say whether the sequencer, or the loop, waits although the transport runs.
    void letSequencerWait(bool on) { seqWaits_ = on; }
    void letLoopWait(bool on) { loopWaits_ = on; }
    /// Whether the sequencer, or the loop, plays when the transport runs.
    bool sequencerRuns() const { return seq_.on() && !seqWaits_; }
    bool loopRuns() const { return looper_.on() && !loopWaits_; }
    /// @brief Return whether a loop has anything in it: notes, or a take on a mic track.
    bool loopFilled(int slot) const { return mic_.on() ? mic_.takes().get(slot) != nullptr : looper_.size(slot) > 0; }
    /// @brief Erase a loop. A take can be brought back.
    void clearLoop(int slot) {
        if (mic_.on()) mic_.takes().set(slot, nullptr);
        else looper_.clear(slot);
    }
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
        fn("osc", static_cast<ParamOwner&>(osc()));
        fn("noise", static_cast<ParamOwner&>(noise()));
        fn("mix", static_cast<ParamOwner&>(mix()));
        fn("filters", static_cast<ParamOwner&>(filters()));
        fn("env", static_cast<ParamOwner&>(env()));
        fn("amp", static_cast<ParamOwner&>(amp()));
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

    /// How many notes it may play at once.
    int noteCount() const { return notes_.choice(NoteSettings::PNotes); }
    /// How many notes sound now, those that fade out included. Audio thread only.
    int activeNotes() const {
        return static_cast<int>(std::count_if(copies_.begin(), copies_.end(), [](const NoteCopy& c) { return c.env.active(); }));
    }
    bool active() const { return activeNotes() > 0; }
    /// True while a note is held, by a key, the pedal or the sequencer. Audio thread only.
    bool holding() const { return sounding_ >= 0; }
    /// True while the track still makes sound, tails included.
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
    /// The note being played, or the newest of them, or -1. For the panel.
    int soundingNote() const { return shownNote_; }
    /// Whether a note is being played. For the panel.
    bool showsNote(int note) const { return note >= 0 && note < 128 && (shownNotes_[note < 64 ? 0 : 1].get() >> (note & 63) & 1u) != 0; }

private:
    /// Where a step-based note source is on the beat grid.
    struct StepGrid {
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
        double from = 0.0;   // where the loop began that it is recorded into
        bool pedal = false;  // the key is up, but the pedal keeps the note
    };

    void resetSound();
    void keyDown(uint8_t note, uint8_t velocity);
    void setHeld(const HeldNotes& now);
    void startNote(int note, int velocity, bool overlapping);
    void stopNote();
    void letGoOf(const HeldNotes& now);
    void followNoteCount();
    void renderCopy(NoteCopy& c, float* out, int frames, const Context& ctx);
    void centerControllers();
    void followSettings();
    bool followBeat(const Context& ctx, int frames);
    void stepSequencer();
    void stepArpeggiator(double beat);
    void stopSequencer();
    void letGoOfRow(int row);
    int rowFor(int note) const;
    /// What the transport makes this track play now.
    struct Plan {
        bool loop = false, sequencer = false;
        int slot = 0;           // which loop
        double from = 0.0;      // where it begins, in quarter notes
        double until = kTied;   // when the song goes on to something else
        bool clip = false;      // whether it is a block of the song, with this shape
        ClipShape shape{};
    };
    void setPlan(const Plan& next);
    Plan planAt(double beat, const Context& ctx) const;
    void followSong(const Context& ctx);
    void followLoop(const Context& ctx, const Plan& plan, double beat, bool jumped);
    int stepPlace(int64_t gridStep, uint32_t random) const;
    void stepLoop(double beat);
    void stopLoop();
    double nextLoopBeat();
    void record(const MidiEvent& ev);
    void recordStep(const MidiEvent& ev);
    void finishRecording(int index);
    void finishAllRecording();
    bool fxRinging() const;
    void note(MidiEvent e);
    void noteStart(int note, int velocity);
    void noteEnds();
    void render(float* left, float* right, int frames, const Context& ctx);
    void processMic(float* left, float* right, int frames, const Context& ctx, const MidiEvent* events, int eventCount);
    void renderNotes(int frames, const Context& ctx);
    void followClip(int at, int frames, const Context& ctx);
    void shapeSound(float* left, float* right, int frames);
    void finishSound(float* left, float* right, int frames, const Context& ctx);
    void finishBlock(float* left, float* right, int frames);
    void renderModulation(int frames, const Context& ctx);

    std::array<NoteCopy, kMaxNotes> copies_;
    int liveNotes_ = 1;       // the note count that the audio thread last acted on
    uint32_t noteClock_ = 0;  // for NoteCopy::age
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
    TrackOutput output_;
    Looper looper_;
    MicPart mic_;
    TrackLabel label_;
    bool micWasOn_ = false;
    Shared<bool> seqWaits_{false}, loopWaits_{false};
    bool transportRan_ = false;  // in the last block
    NoteSettings notes_;

    float sr_ = 48000.f;
    HeldNotes held_;
    StepGrid seqGrid_, arpGrid_;
    double expectedBeat_ = kTied;  // where the next block starts if the song just goes on
    uint32_t seed_ = 1;

    std::array<LoopHeld, 16> loopHeld_{};
    int loopHeldCount_ = 0;
    /// A key that filled a step. How long it is held becomes the step's gate.
    struct StepKey {
        int note = -1;    // while the key is down
        int filled = -1;  // the note it put into its row
        int position = 0;
        double beat = 0.0;
    };
    std::array<StepKey, kSeqRows> stepKeys_{};  // one per row
    int64_t stepBeingFilled_ = kNoStep;         // while it plays: the grid step that gets the keys now
    int stepRow_ = 0;                           // and the row for the next key
    int enteredStep_ = -1;                      // while it stands still: the step whose chord is being pressed
    /// The note that a row of the sequencer holds down.
    struct SeqHeld {
        int note = -1;
        double offBeat = kTied;
    };
    std::array<SeqHeld, kSeqRows> seqHeld_{};
    int64_t skippedStep_ = kNoStep;  // heard live already, because its key came a little early
    static constexpr int64_t kNoStep = std::numeric_limits<int64_t>::min();
    std::array<Recorded, 16> recorded_{};
    int recordedCount_ = 0;
    std::array<double, Looper::kCapacity> notBefore_{};  // when a new loop note may sound for the first time
    const SongLane* lane_ = nullptr;
    Plan plan_{};
    int recordSlot_ = 0;           // the loop that the keys go to
    double recordBeats_ = 0.0;     // and its length
    double loopBeats_ = 0.0;       // length of the loop that plays
    double loopDone_ = 0.0;        // everything up to this beat has been played
    double nowBeat_ = 0.0;         // where in the block we are
    int loopGeneration_ = 0;
    /// What nextLoopBeat() found, and what it depends on. A long loop has too many notes to look through them
    /// all several times in each block.
    struct NextLoop {
        double done = -1.0;
        double until = -1.0;
        int size = -1;
        int generation = -1;
        double beat = kTied;
    };
    NextLoop nextLoop_{};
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
    // The shape of the song's block that plays.
    ClipPoint clipLast_{};    // what it asked for last
    bool clipHolds_ = false;  // the block is over, but its last notes still fade out at the level that it had
    bool clipFresh_ = false;  // a block begins in silence, so it can begin at its level at once
    bool clipShapes_ = false; // whether there is anything to do in this block of audio
    Smoother clipGain_{}, clipTone_{}, clipPan_{};
    ClipFilter clipFilter_;
    Shared<float> peak_{0.f};
    Shared<int> shownNote_{-1};
    std::array<Shared<uint64_t>, 2> shownNotes_{};  // one bit per note

    // For recordings: what this block played, and which notes were told to have started.
    std::array<MidiEvent, 256> played_{};
    int playedCount_ = 0;
    int playedAt_ = 0;  // where in the block we are
    std::bitset<128> playing_{}, playingBefore_{};
    MidiEvent bend_{}, wheel_{}, bendBefore_{}, wheelBefore_{};

    std::array<float, kMaxBlock> buf_{}, copyBuf_{}, powerBuf_{}, noiseBuf_{}, envBuf_{}, lfoBuf_{}, centsBuf_{}, octBuf_{}, volBuf_{}, clipGainBuf_{}, clipToneBuf_{}, clipPanBuf_{};
};

}  // namespace synth
