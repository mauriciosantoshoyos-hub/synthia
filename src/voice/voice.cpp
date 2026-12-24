// SPDX-License-Identifier: GPL-3.0-or-later
#include "voice/voice.h"

#include "core/dsp.h"

#include <algorithm>
#include <cmath>

namespace synth {
namespace {
constexpr const char* kTriggers[] = {"Retrigger", "Legato"};
const std::array<ParamInfo, NoteSettings::PCount> kNoteParams{{
    {"trigger", "Trigger", 0, 1, 0, "", ParamCurve::Linear, false, 1, kTriggers, 2},
    {"glide", "Glide", 0, 2, 0, "s", ParamCurve::Linear, false},
    {"bend", "Bend range", 0, 12, 2, "st", ParamCurve::Linear, false, 1},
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

Voice::Voice() = default;

void Voice::prepare(float sampleRate, int maxBlock) {
    sr_ = sampleRate;
    fadeLength_ = std::max(1, static_cast<int>(0.005f * sampleRate));
    for (Module* m : std::initializer_list<Module*>{&osc_, &noise_, &mix_, &filters_, &env_, &amp_, &lfo1_, &lfo2_})
        m->prepare(sampleRate, maxBlock);
    for (Effect* fx : effects()) fx->prepare(sampleRate, maxBlock);
    for (Smoother* s : {&pitchDepth_, &cutoffDepth_, &volumeDepth_}) s->prepare(sampleRate);
    volumeMod_.prepare(sampleRate, 1.5f);
    reset();
}

/// Clear oscillators, filters, envelopes and effects, but keep held notes and controller positions.
void Voice::resetSound() {
    for (Module* m : std::initializer_list<Module*>{&osc_, &noise_, &mix_, &filters_, &env_, &amp_, &lfo1_, &lfo2_})
        m->reset();
    for (Effect* fx : effects()) fx->reset();
    for (Smoother* s : {&pitchDepth_, &cutoffDepth_, &volumeDepth_, &volumeMod_}) s->reset();
    awake_ = false;
    quietFrames_ = 0;
    fadeLeft_ = 0;
}

void Voice::reset() {
    resetSound();
    held_ = HeldNotes{};
    seqTrack_ = StepTrack{};
    arpTrack_ = StepTrack{};
    seqRunning_ = false;
    seq_.setPosition(-1);
    arpWasOn_ = arp_.on();
    pedalDown_ = false;
    sounding_ = -1;
    pitchBend_ = 0.f;
    modWheel_ = 1.f;
    peak_ = 0.f;
    shownNote_ = -1;
}

void Voice::silence() {
    held_ = HeldNotes{};
    pedalDown_ = false;
    seqTrack_.note = arpTrack_.note = -1;
    arpTrack_.count = 0;
    sounding_ = -1;
    env_.noteOff();
    if (awake_ && fadeLeft_ == 0) fadeLeft_ = fadeLength_;
}

void Voice::startNote(int note, int velocity, bool overlapping) {
    if (fadeLeft_ > 0) resetSound();  // a panic fade must not swallow a new note
    const bool slide = overlapping && notes_.flag(NoteSettings::PTrigger) && env_.active();
    osc_.setNote(static_cast<float>(note), slide ? notes_.param(NoteSettings::PGlide) : 0.f);
    amp_.setVelocity(static_cast<float>(velocity) / 127.f, !env_.active());
    filters_.setVelocity(static_cast<float>(velocity) / 127.f);
    if (!slide) env_.noteOn();
    sounding_ = note;
    awake_ = true;
    quietFrames_ = 0;
}

void Voice::stopNote() {
    env_.noteOff();
    sounding_ = -1;
}

void Voice::keyDown(uint8_t note, uint8_t velocity) {
    const bool latch = arp_.on() && arp_.flag(Arpeggiator::PHold);
    HeldNotes now = held_;
    // With Hold on, the first key of a new chord replaces the chord that was latched.
    if (latch && !anyHeldBy(now, kHeldByKey)) now = withoutReasons(now, kHeldByLatch);
    now = withNote(now, note, velocity, static_cast<uint8_t>(kHeldByKey | (latch ? kHeldByLatch : 0)));
    held_ = now;
    if (!arp_.on()) startNote(note, velocity, sounding_ >= 0);
}

/// Take over a set that lost notes. Without the arpeggiator the newest remaining note sounds.
void Voice::setHeld(const HeldNotes& now) {
    held_ = now;
    if (held_.empty()) {
        if (sounding_ >= 0) stopNote();
        arpTrack_.note = -1;
        arpTrack_.count = 0;
        return;
    }
    if (arp_.on() || held_.newest().note == sounding_) return;
    const HeldNote n = held_.newest();
    osc_.setNote(n.note, notes_.flag(NoteSettings::PTrigger) ? notes_.param(NoteSettings::PGlide) : 0.f);
    amp_.setVelocity(static_cast<float>(n.velocity) / 127.f, false);
    filters_.setVelocity(static_cast<float>(n.velocity) / 127.f);
    sounding_ = n.note;
}

void Voice::handleMidi(const MidiEvent& ev) {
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
    } else if (ev.isSilence()) {
        silence();
    }
}

/// React to arpeggiator switches that changed since the last block.
void Voice::followSettings() {
    const bool on = arp_.on();
    if (!on || !arp_.flag(Arpeggiator::PHold)) {
        if (anyHeldBy(held_, kHeldByLatch)) setHeld(withoutReasons(held_, kHeldByLatch));
    }
    if (on == arpWasOn_) return;
    arpWasOn_ = on;
    arpTrack_.note = -1;
    arpTrack_.count = 0;
    if (sounding_ >= 0) stopNote();
    if (!on && !held_.empty()) startNote(held_.newest().note, held_.newest().velocity, false);
}

void Voice::stopSequencer() {
    seqRunning_ = false;
    seq_.setPosition(-1);
    if (seqTrack_.note >= 0) {
        const int note = seqTrack_.note;
        seqTrack_.note = -1;
        setHeld(withoutReasons(held_, kHeldBySequencer, note));
    }
}

/// Play one sequencer step. The sequencer "holds" its note like a second pair of hands.
void Voice::stepSequencer(double beat) {
    const double length = kStepRateBeats[seq_.choice(Sequencer::PRate)];
    seqTrack_.random = nextRandom(seqTrack_.random);
    const int position = seqPosition(seq_.direction(), seqTrack_.count++, seq_.length(), seqTrack_.random);
    seq_.setPosition(position);
    const SeqStep s = seq_.step(position);
    const int previous = seqTrack_.note;
    seqTrack_.note = -1;
    // A tied step (gate 100%) lets go of the old note only after the new one starts, which makes legato work.
    if (s.on) {
        if (previous == s.note) held_ = withoutReasons(held_, kHeldBySequencer, previous);
        held_ = withNote(held_, s.note, s.vel, kHeldBySequencer);
        seqTrack_.note = s.note;
        seqTrack_.offBeat = s.gate >= 0.999f ? -1.0 : beat + static_cast<double>(s.gate) * length;
        if (!arp_.on()) startNote(s.note, s.vel, sounding_ >= 0);
    }
    if (previous >= 0 && !(s.on && previous == s.note)) setHeld(withoutReasons(held_, kHeldBySequencer, previous));
}

void Voice::stepArpeggiator(double beat) {
    const double length = kStepRateBeats[arp_.choice(Arpeggiator::PRate)];
    arpTrack_.random = nextRandom(arpTrack_.random);
    const HeldNote n = arpNote(held_, arp_.pattern(), arp_.choice(Arpeggiator::POctaves), arpTrack_.count++,
                               arpTrack_.random);
    const float gate = arp_.param(Arpeggiator::PGate);
    arpTrack_.offBeat = gate >= 0.999f ? -1.0 : beat + static_cast<double>(gate) * length;
    arpTrack_.note = n.note;
    startNote(n.note, n.velocity, sounding_ >= 0);
}

void Voice::process(float* left, float* right, int frames, const Context& ctx, const MidiEvent* events,
                    int eventCount) {
    frames = std::min(frames, kMaxBlock);
    if (!left || !right || frames <= 0) return;
    followSettings();

    const double seqLength = kStepRateBeats[seq_.choice(Sequencer::PRate)];
    const double seqSwing = seq_.param(Sequencer::PSwing);
    const double arpLength = kStepRateBeats[arp_.choice(Arpeggiator::PRate)];
    const double arpSwing = arp_.param(Arpeggiator::PSwing);

    if (seqRunning_ && (!ctx.playing || !seq_.on() || ctx.restarted)) stopSequencer();
    if (!seqRunning_ && ctx.playing && seq_.on()) {
        seqRunning_ = true;
        seqTrack_.count = 0;
    }
    // After the beat jumps (transport start, or a plugin host seeking), a note must not wait for its old end.
    if (seqTrack_.offBeat > ctx.beatStart + 2.0) seqTrack_.offBeat = ctx.beatStart;
    if (arpTrack_.offBeat > ctx.beatStart + 2.0) arpTrack_.offBeat = ctx.beatStart;
    seqTrack_.next = firstGridStep(ctx.beatStart, seqLength, seqSwing);
    arpTrack_.next = firstGridStep(ctx.beatStart, arpLength, arpSwing);

    int pos = 0, ev = 0;
    while (pos < frames) {
        // Everything due now, in the order a player would do it: let go, then press, then arpeggiate.
        const auto due = [&](double beat) { return offsetOf(beat, ctx, frames) <= pos; };
        if (seqTrack_.note >= 0 && seqTrack_.offBeat >= 0.0 && due(seqTrack_.offBeat)) {
            const int note = seqTrack_.note;
            seqTrack_.note = -1;
            setHeld(withoutReasons(held_, kHeldBySequencer, note));
        }
        if (arpTrack_.note >= 0 && arpTrack_.offBeat >= 0.0 && due(arpTrack_.offBeat)) {
            arpTrack_.note = -1;
            stopNote();
        }
        while (ev < eventCount && events[ev].sampleOffset <= pos) handleMidi(events[ev++]);
        while (seqRunning_ && due(gridBeat(seqTrack_.next, seqLength, seqSwing)))
            stepSequencer(gridBeat(seqTrack_.next++, seqLength, seqSwing));
        while (due(gridBeat(arpTrack_.next, arpLength, arpSwing))) {
            const double beat = gridBeat(arpTrack_.next++, arpLength, arpSwing);
            if (arp_.on() && !held_.empty()) stepArpeggiator(beat);
        }

        int end = frames;
        const auto stopAt = [&](int offset) {
            if (offset > pos) end = std::min(end, offset);
        };
        if (ev < eventCount) stopAt(events[ev].sampleOffset);
        if (seqTrack_.note >= 0 && seqTrack_.offBeat >= 0.0) stopAt(offsetOf(seqTrack_.offBeat, ctx, frames));
        if (arpTrack_.note >= 0 && arpTrack_.offBeat >= 0.0) stopAt(offsetOf(arpTrack_.offBeat, ctx, frames));
        if (seqRunning_) stopAt(offsetOf(gridBeat(seqTrack_.next, seqLength, seqSwing), ctx, frames));
        if (arp_.on()) stopAt(offsetOf(gridBeat(arpTrack_.next, arpLength, arpSwing), ctx, frames));

        render(left + pos, right + pos, end - pos, ctx);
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
    quietFrames_ = (peak > 1.0e-5f || env_.active() || fxRinging()) ? 0 : quietFrames_ + frames;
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

void Voice::render(float* left, float* right, int frames, const Context& ctx) {
    renderModulation(frames, ctx);  // runs while silent too: the LFOs are free-running
    if (!awake_) {
        std::fill(left, left + frames, 0.f);
        std::fill(right, right + frames, 0.f);
        return;
    }
    AudioBlock sound = monoBlock(buf_.data(), frames);
    AudioBlock noise = monoBlock(noiseBuf_.data(), frames);
    AudioBlock env = monoBlock(envBuf_.data(), frames);

    osc_.setBend(pitchBend_ * notes_.param(NoteSettings::PBend));
    osc_.setPitchModCents(centsBuf_.data(), frames);
    osc_.process(sound, ctx);
    noise_.process(noise, ctx);
    mix_.setNoise(noiseBuf_.data(), frames);
    mix_.process(sound, ctx);
    filters_.setCutoffModOct(octBuf_.data(), frames);
    filters_.process(sound, ctx);
    env_.process(env, ctx);
    amp_.setEnv(envBuf_.data(), frames);
    amp_.setVolMod(volBuf_.data(), frames);
    amp_.process(sound, ctx);

    std::copy(buf_.begin(), buf_.begin() + frames, left);
    std::copy(buf_.begin(), buf_.begin() + frames, right);
    for (Effect* fx : effects()) fx->process(left, right, frames, ctx);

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
