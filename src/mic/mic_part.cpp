// SPDX-License-Identifier: GPL-3.0-or-later
#include "mic/mic_part.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace synth {
namespace {
constexpr int kFade = 240;  // 5 ms where a recording meets what was there before

/// Return how many samples a loop lasts.
double loopFrames(double beats, float bpm, float rate) { return beats * 60.0 / static_cast<double>(bpm) * static_cast<double>(rate); }
}  // namespace

void MicPart::begin(int slot, double beats, float rate, float bpm, std::string id) {
    const int frames = static_cast<int>(std::lround(loopFrames(beats, bpm, rate)));
    auto take = std::make_shared<Take>(std::move(id), frames, rate, bpm);
    if (const TakePtr old = takes_.get(slot); old && old->frames() == take->frames() && old->rate() == rate)
        for (int i = 0; i < old->used(); ++i) take->put(i, old->at(i));
    take->setOpen(true);
    takes_.set(slot, std::move(take));
}

void MicPart::reset() {
    if (writer_.take) writer_.take->setOpen(false);
    writer_ = {};
    writing_ = false;
    heads_.fill({});
    hearGain_ = 0.f;
}

/// Return the next sample and move on. The ends of a take are faded over 2 ms, so that no round begins with a click.
float MicPart::Head::next(float ramp) {
    const double end = std::min(length, static_cast<double>(take->frames()));
    float out = 0.f;
    if (at < end) {
        const int i = static_cast<int>(at);
        const float t = static_cast<float>(at - i);
        const float a = take->at(i), b = t > 0.f && i + 1 < take->frames() ? take->at(i + 1) : 0.f;
        const float edge = std::min({1.f, static_cast<float>(at + 1.0) * ramp, static_cast<float>(end - at) * ramp});
        out = (t > 0.f ? a + t * (b - a) : a) * edge * gain;
    }
    gain = std::clamp(gain + (leaving ? -ramp : ramp), 0.f, 1.f);
    at += step;
    if (at >= length - 1.0e-6) at -= length;
    if (leaving && gain <= 0.f) take = nullptr;
    return out;
}

void MicPart::followWriter(const Part& part, double beat, bool jumped, const Context& ctx, Looper& looper) {
    Writer& w = writer_;
    const bool wanted = part.playing && looper.recording();
    const int slot = looper.slot();
    if (w.take && takes_.live(w.slot) != w.take) {  // it was taken away, or a new recording begins
        w = {};
        writing_ = false;
    }
    if (w.take && w.elapsed >= w.take->frames()) {  // one round is complete; what is still on its way belongs to it
        if (looper.recording()) looper.setParam(Looper::PRecord, 0.f);
        return;
    }
    if (w.take) {
        const bool other = w.slot != slot || w.beats != looper.beats(slot) || w.take->bpm() != ctx.bpm;
        if (w.left >= 0 || (wanted && !jumped && !other)) return;
        w.left = late_ + kFade;
        looper.setParam(Looper::PRecord, 0.f);
        return;
    }
    if (!wanted) return;
    Take* const take = takes_.live(slot);
    const double beats = looper.beats(slot);
    const bool fits = take && take->open() && take->rate() == ctx.sampleRate && take->bpm() == ctx.bpm &&
                      std::fabs(loopFrames(beats, ctx.bpm, ctx.sampleRate) - take->frames()) < 1.0;
    if (!fits) {
        looper.setParam(Looper::PRecord, 0.f);
        return;
    }
    // In line with the rounds that play, or else with bar 1.
    const double turns = (beat - (part.take && part.slot == slot ? part.from : 0.0)) / beats;
    late_ = std::clamp(ctx.micDelay, 0, take->frames() - 1);
    w = Writer{take, slot, static_cast<int>(std::lround((turns - std::floor(turns)) * take->frames())) % take->frames(), late_, 0, 0, -1, beats};
    recordings_ = recordings_ + 1;
    writing_ = true;
}

void MicPart::follow(const Part& part, double beat, bool jumped, const Context& ctx, Looper& looper) {
    followWriter(part, beat, jumped, ctx, looper);
    const double beats = looper.beats(part.slot);
    // Nobody wants to hear the old take while singing the new one.
    const bool replacing = writer_.take && writer_.slot == part.slot && writer_.left < 0 && writer_.elapsed < writer_.take->frames();
    Take* const take = part.playing && part.take && !replacing ? takes_.live(part.slot) : nullptr;
    Head& now = heads_[0];
    const double turns = (beat - part.from) / beats, share = turns - std::floor(turns);
    looper.setPosition(part.playing && (part.take ? part.slot == looper.slot() : replacing) ? static_cast<float>(share) : -1.f);
    if (!take) {
        if (now.take && !now.leaving) {
            now.leaving = true;
            heads_[1] = std::exchange(now, Head{});
        }
        return;
    }
    const double length = loopFrames(beats, ctx.bpm, take->rate());
    double at = share * length;
    if (std::fabs(at - std::round(at)) < 1.0e-3) at = std::round(at);
    if (at >= length - 1.0e-6) at = 0.0;
    const double step = static_cast<double>(take->rate()) / static_cast<double>(ctx.sampleRate);
    const double off = std::fabs(at - now.at), apart = std::min(off, std::fabs(length - off));
    if (now.take == take && apart < 0.001 * static_cast<double>(take->rate())) {
        now.at = at;
        now.length = length;
        now.step = step;
        return;
    }
    if (now.take) {
        now.leaving = true;
        heads_[1] = now;
    }
    now = Head{take, at, length, step, at < 1.0 ? 1.f : 0.f, false};
}

int MicPart::until() const {
    const Writer& w = writer_;
    return w.take && w.left < 0 && w.elapsed < w.take->frames() ? w.take->frames() - w.elapsed : std::numeric_limits<int>::max();
}

void MicPart::write(const float* mic, int frames) {
    Writer& w = writer_;
    if (!w.take) return;
    const int all = w.take->frames();
    w.elapsed = std::min(all, w.elapsed + frames);
    for (int i = 0; i < frames; ++i) {
        const int toGo = std::min(all - w.count, w.left >= 0 ? w.left : all);
        if (toGo <= 0) {
            w.take->setOpen(false);
            w = {};
            writing_ = false;
            return;
        }
        if (w.left > 0) --w.left;
        if (w.skip > 0) {
            --w.skip;
            continue;
        }
        const float share = std::min(1.f, static_cast<float>(std::min(w.count + 1, toGo)) / static_cast<float>(kFade));
        const float old = w.take->at(w.at), x = mic ? mic[i] : 0.f;
        w.take->put(w.at, share >= 1.f ? x : old + share * (x - old));
        w.at = w.at + 1 == all ? 0 : w.at + 1;
        ++w.count;
    }
}

void MicPart::process(float* out, const float* mic, int frames, float sampleRate) {
    const float ramp = 1.f / (0.002f * sampleRate), hearRamp = 1.f / (0.005f * sampleRate);
    std::fill(out, out + frames, 0.f);
    for (Head& h : heads_)
        for (int i = 0; i < frames && h.take; ++i) out[i] += h.next(ramp);
    const float target = hears_ && mic ? 1.f : 0.f;
    for (int i = 0; i < frames && (target > 0.f || hearGain_ > 0.f); ++i) {
        hearGain_ = std::clamp(hearGain_ + (target > 0.f ? hearRamp : -hearRamp), 0.f, 1.f);
        if (mic) out[i] += mic[i] * hearGain_;
    }
    if (!mic) hearGain_ = 0.f;
    write(mic, frames);
}

}  // namespace synth
