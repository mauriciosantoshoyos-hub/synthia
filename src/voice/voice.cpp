// SPDX-License-Identifier: GPL-3.0-or-later
#include "voice/voice.h"

#include "core/dsp.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace synth {
namespace {
constexpr const char* kTriggers[] = {"Retrigger", "Legato"};
const std::array<ParamInfo, NoteSettings::PCount> kNoteParams{{
    {"trigger", "Trigger", 0, 1, 0, "", ParamCurve::Linear, false, 1, kTriggers, 2},
    {"glide", "Glide", 0, 2, 0, "s", ParamCurve::Linear, false},
    {"bend", "Bend range", 0, 12, 2, "st", ParamCurve::Linear, false, 1},
    {"count", "Notes", 1, kMaxNotes, 1, "", ParamCurve::Linear, false, 1},
}};
const std::array<ParamInfo, VoiceOutput::PCount> kOutputParams{{
    {"out.level", "Level", -24, 18, 0, "dB", ParamCurve::Linear, false},
}};

/// Return the first sample of the block at which `beat` has been reached, or `frames` if it isn't.
int offsetOf(double beat, const Context& ctx, int frames) {
    if (ctx.beatsPerSample <= 0.0) return frames;
    const double end = ctx.beatStart + ctx.beatsPerSample * frames;
    if (beat >= end) return frames;
    const double samples = std::ceil((beat - ctx.beatStart) / ctx.beatsPerSample);
    return static_cast<int>(std::clamp(samples, 0.0, static_cast<double>(frames - 1)));
}
}  // namespace

NoteSettings::NoteSettings() : ParamOwner(kNoteParams) {}
VoiceOutput::VoiceOutput() : ParamOwner(kOutputParams) {}

Voice::Voice() = default;

void Voice::prepare(float sampleRate, int maxBlock) {
    sr_ = sampleRate;
    fadeLength_ = std::max(1, static_cast<int>(0.005f * sampleRate));
    for (NoteCopy& c : copies_) c.prepare(sampleRate, maxBlock);
    for (Lfo* l : {&lfo1_, &lfo2_}) l->prepare(sampleRate, maxBlock);
    for (Effect* fx : effects()) fx->prepare(sampleRate, maxBlock);
    for (Smoother* s : {&pitchDepth_, &cutoffDepth_, &volumeDepth_}) s->prepare(sampleRate);
    volumeMod_.prepare(sampleRate, 1.5f);
    level_.prepare(sampleRate);
    reset();
}

/// Clear oscillators, filters, envelopes and effects, but keep held notes, controller positions and the
/// free-running LFOs.
void Voice::resetSound() {
    for (NoteCopy& c : copies_) c.reset();
    for (Effect* fx : effects()) fx->reset();
    for (Smoother* s : {&pitchDepth_, &cutoffDepth_, &volumeDepth_, &volumeMod_, &level_}) s->reset();
    awake_ = false;
    quietFrames_ = 0;
    fadeLeft_ = 0;
}

void Voice::reset() {
    resetSound();
    lfo1_.reset();
    lfo2_.reset();
    held_ = HeldNotes{};
    seqTrack_ = StepTrack{};
    arpTrack_ = StepTrack{};
    seqHeld_.fill({});
    seqTrack_.random = seed_;
    arpTrack_.random = nextRandom(seed_);
    expectedBeat_ = kTied;
    loopHeldCount_ = recordedCount_ = 0;
    looping_ = recording_ = false;
    looper_.setPosition(-1.f);
    seqRunning_ = false;
    seq_.setPosition(-1);
    arpWasOn_ = arp_.on();
    pedalDown_ = false;
    sounding_ = -1;
    pitchBend_ = 0.f;
    modWheel_ = 1.f;
    peak_ = 0.f;
    shownNote_ = -1;
    for (auto& bits : shownNotes_) bits = 0;
    for (NoteCopy& c : copies_) c.held = false;
    liveNotes_ = noteCount();
}

void Voice::silence() {
    finishAllRecording();
    loopHeldCount_ = 0;
    held_ = HeldNotes{};
    pedalDown_ = false;
    seqHeld_.fill({});
    arpTrack_.note = -1;
    arpTrack_.count = 0;
    sounding_ = -1;
    for (NoteCopy& c : copies_) c.letGo();
    if (awake_ && fadeLeft_ == 0) fadeLeft_ = fadeLength_;
}

void Voice::seed(uint32_t s) {
    seed_ = s;
    for (std::size_t i = 0; i < copies_.size(); ++i) copies_[i].noise.seed(s + 104729u * static_cast<uint32_t>(i));
    seqTrack_.random = s;
    arpTrack_.random = nextRandom(s);
}

void Voice::centerControllers() {
    pitchBend_ = 0.f;
    modWheel_ = 1.f;
    pedalDown_ = false;
}

void Voice::letGoOfKeyboard() {
    centerControllers();
    setHeld(withoutReasons(held_, kHeldByKey | kHeldByPedal | kHeldByLatch));
}

void Voice::clearPlayed() {
    playedCount_ = 0;
    playedAt_ = 0;
    playingBefore_ = playing_;
    bendBefore_ = bend_;
    wheelBefore_ = wheel_;
}

void Voice::note(MidiEvent e) {
    if (playedCount_ == static_cast<int>(played_.size())) return;
    e.status = e.type();
    e.sampleOffset = playedAt_;
    played_[static_cast<std::size_t>(playedCount_++)] = e;
}

/// Tell the recording that a note starts. Notes that ended by now end first, so that only those that really
/// overlap do so in the file.
void Voice::noteStart(int n, int velocity) {
    noteEnds();
    if (playedCount_ + 2 > static_cast<int>(played_.size())) return;
    if (playing_.test(static_cast<std::size_t>(n))) note(noteOffEvent(0, n));
    playing_.set(static_cast<std::size_t>(n));
    note(noteOnEvent(0, n, std::max(1, velocity)));
}

/// Tell the recording about notes that aren't held any more. With the arpeggiator on, only its own note counts.
void Voice::noteEnds() {
    if (playing_.none()) return;
    std::bitset<128> still;
    if (arp_.on()) {
        if (sounding_ >= 0) still.set(static_cast<std::size_t>(sounding_));
    } else {
        for (int i = 0; i < held_.count; ++i) still.set(held_.notes[static_cast<std::size_t>(i)].note);
    }
    for (std::size_t n = 0; n < playing_.size(); ++n) {
        if (!playing_.test(n) || still.test(n)) continue;
        if (playedCount_ == static_cast<int>(played_.size())) return;  // told with the next block
        playing_.reset(n);
        note(noteOffEvent(0, static_cast<int>(n)));
    }
}

void Voice::startNote(int note, int velocity, bool overlapping) {
    noteStart(note, velocity);
    // A panic fade must not swallow a new note. And a voice that slept takes over settings that changed
    // meanwhile at once: gliding there from the old sound would color the start of the note.
    if (fadeLeft_ > 0 || !awake_) resetSound();
    const bool poly = liveNotes_ > 1;
    NoteCopy& c = copies_[static_cast<std::size_t>(poly ? copyFor(note, copies_, liveNotes_) : 0)];
    const bool slide = overlapping && notes_.flag(NoteSettings::PTrigger) && (poly || c.env.active());
    const float glide = slide ? notes_.param(NoteSettings::PGlide) : 0.f;
    if (poly && !c.env.active()) {
        // This copy was silent, perhaps for long. It starts afresh, with the settings as they are now.
        c.reset();
        c.followSettingsOf(copies_[0]);
    }
    // With several notes, a glide starts from the note before, and that one goes on by itself.
    if (poly && glide > 0.f && sounding_ >= 0 && c.note != note) c.osc.setNote(static_cast<float>(sounding_));
    c.osc.setNote(static_cast<float>(note), glide);
    c.amp.setVelocity(static_cast<float>(velocity) / 127.f, !c.env.active());
    c.filters.setVelocity(static_cast<float>(velocity) / 127.f);
    if (poly || !slide) c.env.noteOn();
    c.note = note;
    c.held = true;
    c.age = ++noteClock_;
    sounding_ = note;
    awake_ = true;
    quietFrames_ = 0;
}

/// Let go of the note that was started last. With the arpeggiator on, there is no other.
void Voice::stopNote() {
    for (NoteCopy& c : copies_)
        if (c.held && (liveNotes_ == 1 || c.note == sounding_)) c.letGo();
    sounding_ = -1;
}

/// With several notes at once: end those that nothing holds any more, and leave the others alone.
void Voice::letGoOf(const HeldNotes& now) {
    const auto stillHeld = [&](int note) {
        return std::any_of(now.notes.begin(), now.notes.begin() + now.count, [&](const HeldNote& n) { return n.note == note; });
    };
    for (NoteCopy& c : copies_)
        if (c.held && !stillHeld(c.note)) c.letGo();
    sounding_ = now.empty() ? -1 : now.newest().note;
}

/// Act on a changed number of notes.
void Voice::followNoteCount() {
    const int count = noteCount();
    if (count == liveNotes_) return;
    for (int i = count; i < kMaxNotes; ++i) copies_[static_cast<std::size_t>(i)].letGo();
    liveNotes_ = count;
    // With one note, the newest key counts. It may have been played by a copy that just went away.
    const NoteCopy& first = copies_[0];
    if (count > 1 || arp_.on() || held_.empty()) return;
    if (!first.held || first.note != held_.newest().note) startNote(held_.newest().note, held_.newest().velocity, false);
}

void Voice::keyDown(uint8_t note, uint8_t velocity) {
    const bool latch = arp_.on() && arp_.flag(Arpeggiator::PHold);
    HeldNotes now = held_;
    // With Hold on, the first key of a new chord replaces the chord that was latched.
    if (latch && !anyHeldBy(now, kHeldByKey)) {
        now = withoutReasons(now, kHeldByLatch);
        arpTrack_.count = 0;
    }
    now = withNote(now, note, velocity, static_cast<uint8_t>(kHeldByKey | (latch ? kHeldByLatch : 0)));
    held_ = now;
    if (!arp_.on()) startNote(note, velocity, sounding_ >= 0);
}

/// Take over a set that lost notes. Without the arpeggiator the newest remaining note sounds.
void Voice::setHeld(const HeldNotes& now) {
    held_ = now;
    if (held_.empty()) {
        if (liveNotes_ > 1 && !arp_.on()) letGoOf(now);
        if (sounding_ >= 0) stopNote();
        arpTrack_.note = -1;
        arpTrack_.count = 0;
        return;
    }
    if (liveNotes_ > 1 && !arp_.on()) return letGoOf(now);
    if (arp_.on() || held_.newest().note == sounding_) return;
    const HeldNote n = held_.newest();
    NoteCopy& c = copies_[0];
    c.osc.setNote(n.note, notes_.flag(NoteSettings::PTrigger) ? notes_.param(NoteSettings::PGlide) : 0.f);
    c.amp.setVelocity(static_cast<float>(n.velocity) / 127.f, false);
    c.filters.setVelocity(static_cast<float>(n.velocity) / 127.f);
    c.note = n.note;
    sounding_ = n.note;
}

void Voice::handleMidi(const MidiEvent& ev) {
    if (recording_) record(ev);
    if (seq_.recording()) recordStep(ev);
    if (ev.type() == 0xE0 || ev.isControl(1)) {
        (ev.isControl(1) ? wheel_ : bend_) = ev;
        note(ev);
    }
    if (ev.isNoteOn()) {
        keyDown(ev.data1, ev.data2);
    } else if (ev.isNoteOff()) {
        setHeld(withKeyUp(held_, ev.data1, pedalDown_));
    } else if (ev.type() == 0xE0) {
        pitchBend_ = clampf((static_cast<float>((ev.data2 << 7) | ev.data1) - 8192.f) / 8191.f, -1.f, 1.f);
    } else if (ev.isControl(1)) {
        modWheel_ = static_cast<float>(ev.data2) / 127.f;
    } else if (ev.isControl(64)) {
        pedalDown_ = ev.data2 >= 64;
        if (!pedalDown_) setHeld(withoutReasons(held_, kHeldByPedal));
    } else if (ev.isControl(121)) {  // reset all controllers: DAWs send it when playback stops
        centerControllers();
        setHeld(withoutReasons(held_, kHeldByPedal));
    } else if (ev.isSilence()) {
        silence();
    }
}

/// React to a note count and arpeggiator switches that changed since the last block.
void Voice::followSettings() {
    followNoteCount();
    const bool on = arp_.on();
    if (!on || !arp_.flag(Arpeggiator::PHold)) {
        if (anyHeldBy(held_, kHeldByLatch)) setHeld(withoutReasons(held_, kHeldByLatch));
    }
    if (on == arpWasOn_) return;
    arpWasOn_ = on;
    arpTrack_.note = -1;
    arpTrack_.count = 0;
    if (sounding_ >= 0) stopNote();
    for (NoteCopy& c : copies_) c.letGo();  // the keys of a chord feed the arpeggiator from now on
    if (on || held_.empty()) return;
    // Without the arpeggiator, as many keys sound as there are notes. The newest ones win.
    const HeldNotes keys = held_;
    for (int i = std::max(0, keys.count - liveNotes_); i < keys.count; ++i) {
        const HeldNote& n = keys.notes[static_cast<std::size_t>(i)];
        startNote(n.note, n.velocity, false);
    }
}

void Voice::stopSequencer() {
    seqRunning_ = false;
    skippedStep_ = kNoStep;
    stepBeingFilled_ = kNoStep;
    enteredStep_ = -1;
    stepKeys_.fill({});
    seq_.setPosition(-1);
    for (int row = 0; row < kSeqRows; ++row) letGoOfRow(row);
}

/// End the note of one row, unless another row holds the same one.
void Voice::letGoOfRow(int row) {
    const int note = std::exchange(seqHeld_[static_cast<std::size_t>(row)].note, -1);
    if (note < 0) return;
    if (std::none_of(seqHeld_.begin(), seqHeld_.end(), [&](const SeqHeld& h) { return h.note == note; }))
        setHeld(withoutReasons(held_, kHeldBySequencer, note));
}

/// Keep the step tracks on the beat grid. While the song simply goes on, each track counts on by itself:
/// hosts round the position they report, and starting over from it could play a step twice or skip one.
/// Returns whether the song jumped to another place.
bool Voice::followBeat(const Context& ctx, int frames) {
    constexpr double kRounding = 0.01;  // quarter notes; 5 ms at 120 BPM
    const bool jumped = ctx.restarted || !(std::fabs(ctx.beatStart - expectedBeat_) <= kRounding);
    expectedBeat_ = ctx.beatStart + ctx.beatsPerSample * frames;
    const auto follow = [&](StepTrack& t, bool on, double length, double swing) {
        if (jumped) t.offBeat = ctx.beatStart;  // the note's end was meant for another place in the song
        const bool goesOn = !jumped && t.counting && t.length == length && t.swing == swing;
        t.counting = on;
        if (goesOn) return;
        t.length = length;
        t.swing = swing;
        t.next = firstGridStep(ctx.beatStart, length, swing);
    };
    if (jumped)
        for (SeqHeld& h : seqHeld_) h.offBeat = ctx.beatStart;
    follow(seqTrack_, seqRunning_, kStepRateBeats[seq_.choice(Sequencer::PRate)], static_cast<double>(seq_.param(Sequencer::PSwing)));
    follow(arpTrack_, arpWasOn_, kStepRateBeats[arp_.choice(Arpeggiator::PRate)], static_cast<double>(arp_.param(Arpeggiator::PSwing)));
    return jumped;
}

/// Play one sequencer step. The sequencer "holds" its note like a second pair of hands.
void Voice::stepSequencer() {
    const double beat = gridBeat(seqTrack_.next, seqTrack_.length, seqTrack_.swing);
    seqTrack_.random = nextRandom(seqTrack_.random);
    const int64_t gridStep = seqTrack_.next++;
    const int position = seqPosition(seq_.direction(), gridStep, seq_.length(), seqTrack_.random);
    seq_.setPosition(position);
    const auto previous = std::exchange(seqHeld_, {});
    bool any = false;
    for (int row = 0; row < liveNotes_ && gridStep != skippedStep_; ++row) {
        const SeqStep s = seq_.step(position, row);
        if (!s.on) continue;
        any = true;
        // A key that is pressed again counts as the newest one.
        if (std::any_of(previous.begin(), previous.end(), [&](const SeqHeld& h) { return h.note == s.note; }))
            held_ = withoutReasons(held_, kHeldBySequencer, s.note);
        held_ = withNote(held_, s.note, s.vel, kHeldBySequencer);
        // The arpeggiator has a gate of its own, so it gets the whole step to play in.
        const bool whole = s.gate >= 0.999f || arp_.on();
        seqHeld_[static_cast<std::size_t>(row)] = {s.note, whole ? kTied : beat + static_cast<double>(s.gate) * seqTrack_.length};
        if (!arp_.on()) startNote(s.note, s.vel, sounding_ >= 0);
    }
    // Each long step starts its arpeggio anew. When a step has room for one note only, the arpeggio runs on
    // across the steps, or nothing but its first note would ever be heard.
    if (any && arp_.on() && seqTrack_.length > 1.001 * arpTrack_.length) arpTrack_.count = 0;
    // A tied step (gate 100%) lets go of the old notes only after the new ones start, which makes legato work.
    for (const SeqHeld& old : previous) {
        const auto same = [&](const SeqHeld& h) { return h.note == old.note; };
        if (old.note >= 0 && std::none_of(seqHeld_.begin(), seqHeld_.end(), same))
            setHeld(withoutReasons(held_, kHeldBySequencer, old.note));
    }
}

/// Return the row for the next key of a chord. A key that is in the chord already keeps its row, and when all
/// rows are full, the first one gives way.
int Voice::rowFor(int note) const {
    for (int row = 0; row < std::min(stepRow_, liveNotes_); ++row)
        if (stepKeys_[static_cast<std::size_t>(row)].filled == note) return row;
    return stepRow_ % liveNotes_;
}

/// Take a key into the pattern. While the sequencer plays, the key goes to the nearest step. While it stands
/// still, the keys that are down together fill the step at the cursor, and then the cursor moves on. The first
/// key replaces what was on the step, and the others join it in the next rows.
void Voice::recordStep(const MidiEvent& ev) {
    if (ev.isNoteOff())
        for (int row = 0; row < kSeqRows; ++row) {
            StepKey& key = stepKeys_[static_cast<std::size_t>(row)];
            if (key.note != ev.data1) continue;
            key.note = -1;
            SeqStep s = seq_.step(key.position, row);
            const double held = nowBeat_ - key.beat;
            if (enteredStep_ >= 0 || !s.on || s.note != ev.data1 || held < 0.0 || seqTrack_.length <= 0.0) continue;
            s.gate = static_cast<float>(std::min(1.0, held / seqTrack_.length));
            seq_.setStep(key.position, s, row);
        }
    const auto isDown = [](const StepKey& k) { return k.note >= 0; };
    const bool chordGoesOn = std::any_of(stepKeys_.begin(), stepKeys_.end(), isDown);
    // Rest, or a click on a step, may have moved the cursor already.
    if (enteredStep_ >= 0 && !chordGoesOn) {
        if (seq_.cursor() == enteredStep_) seq_.advanceCursor();
        enteredStep_ = -1;
    }
    if (!ev.isNoteOn()) return;
    if (!seqRunning_) {
        const int position = seq_.cursor();
        const bool first = enteredStep_ != position;
        const float gate = seq_.step(position).gate;
        if (first) {
            seq_.silenceStep(position);
            stepKeys_.fill({});
            stepRow_ = 0;
        }
        const int row = rowFor(ev.data1);
        if (row == stepRow_ % liveNotes_) ++stepRow_;
        seq_.setStep(position, {true, ev.data1, ev.data2, gate}, row);
        // With one note there is no chord to wait for.
        if (liveNotes_ == 1) return seq_.advanceCursor();
        enteredStep_ = position;
        stepKeys_[static_cast<std::size_t>(row)] = {ev.data1, ev.data1, position, nowBeat_};
        return;
    }
    const auto beatOf = [&](int64_t step) { return gridBeat(step, seqTrack_.length, seqTrack_.swing); };
    // In random order nobody knows which step comes next, so the key belongs to the one that plays now.
    const bool random = seq_.direction() == SeqDirection::Random;
    const bool early = !random && beatOf(seqTrack_.next) - nowBeat_ < nowBeat_ - beatOf(seqTrack_.next - 1);
    const int64_t gridStep = early ? seqTrack_.next : seqTrack_.next - 1;
    if (early) skippedStep_ = gridStep;
    const int position = random ? std::max(0, seq_.position()) : seqPosition(seq_.direction(), gridStep, seq_.length(), 0);
    if (stepBeingFilled_ != gridStep) {
        seq_.silenceStep(position);
        for (StepKey& k : stepKeys_) k.filled = -1;
        stepBeingFilled_ = gridStep;
        stepRow_ = 0;
    }
    const int row = rowFor(ev.data1);
    if (row == stepRow_ % liveNotes_) ++stepRow_;
    seq_.setStep(position, {true, ev.data1, ev.data2, 0.5f}, row);
    stepKeys_[static_cast<std::size_t>(row)] = {ev.data1, ev.data1, position, nowBeat_};
}

// --- The loop ----------------------------------------------------------------------------------

/// Start, stop or move the loop as its switches and the transport ask.
void Voice::followLoop(const Context& ctx, bool jumped) {
    nowBeat_ = ctx.beatStart;
    const bool record = ctx.playing && looper_.recording() && looper_.filling();
    if (recording_ && (!record || jumped || loopBeats_ != looper_.beats())) finishAllRecording();
    recording_ = record;

    const bool loop = ctx.playing && looper_.on();
    if (looping_ && (!loop || jumped || loopBeats_ != looper_.beats())) stopLoop();
    loopBeats_ = looper_.beats();
    if (loop && !looping_) loopDone_ = ctx.beatStart - 1.0e-9;  // a note right here still plays
    if ((loop && !looping_) || loopGeneration_ != looper_.generation()) {
        loopGeneration_ = looper_.generation();
        notBefore_.fill(-kTied);
    }
    looping_ = loop;
    looper_.setPosition(loop ? static_cast<float>(ctx.beatStart / loopBeats_ - std::floor(ctx.beatStart / loopBeats_)) : -1.f);
}

/// Return when the next note of the loop starts, or infinity if it is empty.
double Voice::nextLoopBeat() const {
    double next = kTied;
    const int notes = looping_ ? looper_.size() : 0;
    for (int i = 0; i < notes; ++i) {
        const double start = static_cast<double>(looper_.note(i).start) / kLoopTicks;
        if (start >= loopBeats_) continue;  // recorded when the loop was longer
        next = std::min(next, nextLoopStart(start, loopBeats_, std::max(loopDone_, notBefore_[static_cast<std::size_t>(i)])));
    }
    return next;
}

/// Play every loop note that starts at `beat`. Like the sequencer, the loop "holds" its notes like another
/// pair of hands, so they feed the arpeggiator too.
void Voice::stepLoop(double beat) {
    for (int i = 0; i < looper_.size(); ++i) {
        const LoopNote n = looper_.note(i);
        const double start = static_cast<double>(n.start) / kLoopTicks;
        if (start >= loopBeats_) continue;
        if (nextLoopStart(start, loopBeats_, std::max(loopDone_, notBefore_[static_cast<std::size_t>(i)])) > beat) continue;
        if (loopHeldCount_ == static_cast<int>(loopHeld_.size())) break;
        for (int k = loopHeldCount_ - 1; k >= 0; --k)  // the same note again: the earlier one ends here
            if (loopHeld_[static_cast<std::size_t>(k)].note == n.note)
                loopHeld_[static_cast<std::size_t>(k)] = loopHeld_[static_cast<std::size_t>(--loopHeldCount_)];
        loopHeld_[static_cast<std::size_t>(loopHeldCount_++)] = {n.note, beat + static_cast<double>(n.length) / kLoopTicks};
        held_ = withNote(held_, n.note, n.velocity, kHeldByLoop);
        if (!arp_.on()) startNote(n.note, n.velocity, sounding_ >= 0);
    }
    loopDone_ = beat;
}

void Voice::stopLoop() {
    looping_ = false;
    loopHeldCount_ = 0;
    setHeld(withoutReasons(held_, kHeldByLoop));
}

/// Take a key into the recording. It joins the loop when it is let go, because only then its length is known.
void Voice::record(const MidiEvent& ev) {
    const auto at = [&](int i) -> Recorded& { return recorded_[static_cast<std::size_t>(i)]; };
    if (ev.isNoteOn()) {
        for (int i = recordedCount_ - 1; i >= 0; --i)
            if (at(i).note == ev.data1) finishRecording(i);
        if (recordedCount_ == static_cast<int>(recorded_.size())) finishRecording(0);
        at(recordedCount_++) = {ev.data1, ev.data2, nowBeat_, false};
    } else if (ev.isNoteOff()) {
        for (int i = recordedCount_ - 1; i >= 0; --i) {
            if (at(i).note != ev.data1) continue;
            if (pedalDown_) at(i).pedal = true;
            else finishRecording(i);
        }
    } else if (ev.isControl(64) && ev.data2 < 64) {
        for (int i = recordedCount_ - 1; i >= 0; --i)
            if (at(i).pedal) finishRecording(i);
    }
}

void Voice::finishRecording(int index) {
    const Recorded key = recorded_[static_cast<std::size_t>(index)];
    recorded_[static_cast<std::size_t>(index)] = recorded_[static_cast<std::size_t>(--recordedCount_)];
    if (loopBeats_ <= 0.0) return;
    const double start = quantized(key.beat, looper_.grid());
    const double length = std::clamp(nowBeat_ - key.beat, 1.0 / 16.0, loopBeats_ - 1.0 / 16.0);
    const double place = start - std::floor(start / loopBeats_) * loopBeats_;
    const int ticks = static_cast<int>(std::lround(place * kLoopTicks)) % static_cast<int>(loopBeats_ * kLoopTicks);
    const int i = looper_.add({ticks, static_cast<int>(std::lround(length * kLoopTicks)), key.note, key.velocity});
    // It was just heard live. Snapping may have moved it a little ahead, but it is not to sound again now.
    if (i >= 0) notBefore_[static_cast<std::size_t>(i)] = start + 0.5 * loopBeats_;
}

void Voice::finishAllRecording() {
    while (recordedCount_ > 0) finishRecording(recordedCount_ - 1);
}

void Voice::stepArpeggiator(double beat) {
    arpTrack_.random = nextRandom(arpTrack_.random);
    const HeldNote n = arpNote(withChords(held_, arp_.choice(Arpeggiator::PChord)), arp_.pattern(), arp_.choice(Arpeggiator::POctaves), arpTrack_.count++,
                               arpTrack_.random);
    const float gate = arp_.param(Arpeggiator::PGate);
    arpTrack_.offBeat = gate >= 0.999f ? kTied : beat + static_cast<double>(gate) * arpTrack_.length;
    arpTrack_.note = n.note;
    startNote(n.note, n.velocity, sounding_ >= 0);
}

void Voice::process(float* left, float* right, int frames, const Context& ctx, const MidiEvent* events,
                    int eventCount) {
    frames = std::min(frames, kMaxBlock);
    if (!left || !right || frames <= 0) return;
    followSettings();

    if (seqRunning_ && (!ctx.playing || !seq_.on() || ctx.restarted)) stopSequencer();
    seqRunning_ = ctx.playing && seq_.on();
    followLoop(ctx, followBeat(ctx, frames));
    const auto nextBeat = [](const StepTrack& t) { return gridBeat(t.next, t.length, t.swing); };

    int pos = 0, ev = 0;
    while (pos < frames) {
        // Everything due now, in the order a player would do it: let go, then press, then arpeggiate.
        const auto due = [&](double beat) { return offsetOf(beat, ctx, frames) <= pos; };
        playedAt_ = pos;
        for (int row = 0; row < kSeqRows; ++row)
            if (const SeqHeld& h = seqHeld_[static_cast<std::size_t>(row)]; h.note >= 0 && due(h.offBeat)) letGoOfRow(row);
        if (arpTrack_.note >= 0 && due(arpTrack_.offBeat)) {
            arpTrack_.note = -1;
            stopNote();
        }
        nowBeat_ = ctx.beatStart + ctx.beatsPerSample * pos;
        for (int i = loopHeldCount_ - 1; i >= 0; --i) {
            const LoopHeld h = loopHeld_[static_cast<std::size_t>(i)];
            if (!due(h.offBeat)) continue;
            loopHeld_[static_cast<std::size_t>(i)] = loopHeld_[static_cast<std::size_t>(--loopHeldCount_)];
            setHeld(withoutReasons(held_, kHeldByLoop, h.note));
        }
        while (ev < eventCount && events[ev].sampleOffset <= pos) handleMidi(events[ev++]);
        for (double beat = nextLoopBeat(); looping_ && due(beat); beat = nextLoopBeat()) stepLoop(beat);
        while (seqRunning_ && due(nextBeat(seqTrack_))) stepSequencer();
        while (arpWasOn_ && due(nextBeat(arpTrack_))) {
            const double beat = nextBeat(arpTrack_);
            ++arpTrack_.next;
            if (!held_.empty()) stepArpeggiator(beat);
        }

        noteEnds();

        int end = frames;
        const auto stopAt = [&](int offset) {
            if (offset > pos) end = std::min(end, offset);
        };
        if (ev < eventCount) stopAt(events[ev].sampleOffset);
        for (const SeqHeld& h : seqHeld_)
            if (h.note >= 0) stopAt(offsetOf(h.offBeat, ctx, frames));
        if (arpTrack_.note >= 0) stopAt(offsetOf(arpTrack_.offBeat, ctx, frames));
        for (int i = 0; i < loopHeldCount_; ++i) stopAt(offsetOf(loopHeld_[static_cast<std::size_t>(i)].offBeat, ctx, frames));
        if (looping_) stopAt(offsetOf(nextLoopBeat(), ctx, frames));
        if (seqRunning_) stopAt(offsetOf(nextBeat(seqTrack_), ctx, frames));
        if (arpWasOn_) stopAt(offsetOf(nextBeat(arpTrack_), ctx, frames));

        Context part = ctx;
        part.beatStart = ctx.beatStart + ctx.beatsPerSample * pos;
        render(left + pos, right + pos, end - pos, part);
        pos = end;
    }

    float peak = 0.f;
    bool finite = true;
    for (int i = 0; i < frames; ++i) {
        peak = std::max(peak, std::max(std::fabs(left[i]), std::fabs(right[i])));
        finite = finite && std::isfinite(left[i]) && std::isfinite(right[i]);
    }
    if (!finite) {  // a bug must cost one block of silence, not a broken voice or a burst of noise
        std::fill(left, left + frames, 0.f);
        std::fill(right, right + frames, 0.f);
        reset();
        return;
    }
    peak_ = peak;
    shownNote_ = sounding_;
    std::array<uint64_t, 2> shown{};
    for (const NoteCopy& c : copies_)
        if (c.held && c.note >= 0) shown[c.note < 64 ? 0 : 1] |= uint64_t{1} << (c.note & 63);
    for (std::size_t i = 0; i < shown.size(); ++i) shownNotes_[i] = shown[i];
    quietFrames_ = (peak > 1.0e-5f || active() || fxRinging()) ? 0 : quietFrames_ + frames;
    if (quietFrames_ > static_cast<int>(0.05f * sr_)) awake_ = false;  // longer than chorus and flanger ring
}

bool Voice::fxRinging() const { return delay_.hasTail() || reverb_.hasTail(); }

/// Fill the pitch, cutoff and volume modulation buffers from the two LFOs.
void Voice::renderModulation(int frames, const Context& ctx) {
    AudioBlock lfo = monoBlock(lfoBuf_.data(), frames);
    pitchDepth_.set(lfo1_.on() ? lfo1_.param(Lfo::PDepth) * modWheel_ : 0.f);
    cutoffDepth_.set(lfo2_.on() ? lfo2_.param(Lfo::PDepth) : 0.f);
    volumeDepth_.set(lfo2_.on() ? lfo2_.param(Lfo::PVolDepth) : 0.f);
    lfo1_.process(lfo, ctx);
    for (int i = 0; i < frames; ++i) {
        const std::size_t k = static_cast<std::size_t>(i);
        centsBuf_[k] = lfoBuf_[k] * pitchDepth_.next();
    }
    lfo2_.process(lfo, ctx);
    for (int i = 0; i < frames; ++i) {
        const std::size_t k = static_cast<std::size_t>(i);
        octBuf_[k] = lfoBuf_[k] * cutoffDepth_.next();
        volumeMod_.set(1.f - volumeDepth_.next() * (0.5f - 0.5f * lfoBuf_[k]));
        volBuf_[k] = volumeMod_.next();
    }
}

/// Render one note: oscillator and noise, through the filters and the amp. Its envelope stays in envBuf_.
void Voice::renderCopy(NoteCopy& c, float* out, int frames, const Context& ctx) {
    AudioBlock sound = monoBlock(out, frames);
    AudioBlock noise = monoBlock(noiseBuf_.data(), frames);
    AudioBlock env = monoBlock(envBuf_.data(), frames);

    c.osc.setBend(pitchBend_ * notes_.param(NoteSettings::PBend));
    c.osc.setPitchModCents(centsBuf_.data(), frames);
    c.osc.process(sound, ctx);
    c.noise.process(noise, ctx);
    c.mix.setNoise(noiseBuf_.data(), frames);
    c.mix.process(sound, ctx);
    c.filters.setCutoffModOct(octBuf_.data(), frames);
    c.filters.process(sound, ctx);
    c.env.process(env, ctx);
    c.amp.setEnv(envBuf_.data(), frames);
    c.amp.setVolMod(volBuf_.data(), frames);
    c.amp.process(sound, ctx);
}

void Voice::render(float* left, float* right, int frames, const Context& ctx) {
    renderModulation(frames, ctx);  // runs while silent too: the LFOs are free-running
    if (!awake_) {
        std::fill(left, left + frames, 0.f);
        std::fill(right, right + frames, 0.f);
        return;
    }
    // One note alone goes straight through, exactly as if there were no other copies.
    bool several = false;
    if (liveNotes_ == 1 || copies_[0].env.active()) renderCopy(copies_[0], buf_.data(), frames, ctx);
    else std::fill(buf_.begin(), buf_.begin() + frames, 0.f);
    for (std::size_t k = 1; k < copies_.size(); ++k) {
        NoteCopy& c = copies_[k];
        if (!c.env.active()) continue;
        if (!several) {
            for (int i = 0; i < frames; ++i) powerBuf_[static_cast<std::size_t>(i)] = copies_[0].env.active() ? envBuf_[static_cast<std::size_t>(i)] * envBuf_[static_cast<std::size_t>(i)] : 0.f;
            several = true;
        }
        c.followSettingsOf(copies_[0]);
        renderCopy(c, copyBuf_.data(), frames, ctx);
        for (int i = 0; i < frames; ++i) {
            const std::size_t n = static_cast<std::size_t>(i);
            buf_[n] += copyBuf_[n];
            powerBuf_[n] += envBuf_[n] * envBuf_[n];
        }
    }
    if (several)
        // Four notes together carry twice the level of one. Half of that is taken back, so that a chord is
        // fuller than a note, but doesn't drive the effects and the limiter as if somebody had turned it up.
        for (int i = 0; i < frames; ++i) {
            const std::size_t n = static_cast<std::size_t>(i);
            if (powerBuf_[n] > 1.f) buf_[n] /= std::sqrt(std::sqrt(powerBuf_[n]));
        }

    std::copy(buf_.begin(), buf_.begin() + frames, left);
    std::copy(buf_.begin(), buf_.begin() + frames, right);
    for (Effect* fx : effects()) fx->process(left, right, frames, ctx);

    level_.set(dbToLin(output_.param(VoiceOutput::PLevel)));
    for (int i = 0; i < frames; ++i) {
        const float g = level_.next();
        left[i] *= g;
        right[i] *= g;
    }

    if (fadeLeft_ > 0) {
        for (int i = 0; i < frames; ++i) {
            const float g = static_cast<float>(fadeLeft_) / static_cast<float>(fadeLength_);
            left[i] *= g;
            right[i] *= g;
            fadeLeft_ = std::max(0, fadeLeft_ - 1);
        }
        if (fadeLeft_ == 0) resetSound();
    }
}

}  // namespace synth
