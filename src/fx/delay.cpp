// SPDX-License-Identifier: GPL-3.0-or-later
#include "fx/delay.h"

#include "notes/rates.h"

#include <algorithm>
#include <cmath>

namespace synth {
namespace {
constexpr const char* kPing[] = {"Straight", "Ping-pong"};
constexpr const char* kTypes[] = {"Room", "Hall", "Plate"};
const std::array<ParamInfo, DelayFx::PCount> kDelayParams{{
    {"dl.on", "On", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"dl.time", "Time", 0.001f, 2, 0.375f, "s", ParamCurve::Log},
    {"dl.fb", "Feedback", 0, 0.95f, 0.35f, "%"},
    {"dl.tone", "Tone", 500, 20000, 6000, "Hz", ParamCurve::Log},
    {"dl.ping", "Echoes", 0, 1, 0, "", ParamCurve::Linear, false, 1, kPing, 2},
    {"dl.mix", "Mix", 0, 1, 0.25f, "%"},
    {"dl.sync", "Sync", 0, kSyncCount - 1, 0, "", ParamCurve::Linear, false, 1, kSyncNames, kSyncCount},
}};
const std::array<ParamInfo, ReverbFx::PCount> kReverbParams{{
    {"rv.on", "On", 0, 1, 0, "", ParamCurve::Linear, false, 1},
    {"rv.type", "Type", 0, 2, 0, "", ParamCurve::Linear, false, 1, kTypes, 3},
    {"rv.size", "Size", 0, 1, 0.7f, "%"},
    {"rv.decay", "Decay", 0.1f, 20, 2.4f, "s", ParamCurve::Log},
    {"rv.damp", "Damp", 0, 1, 0.25f, "%"},
    {"rv.pre", "Pre-delay", 0, 0.2f, 0.02f, "s"},
    {"rv.mix", "Mix", 0, 1, 0.25f, "%"},
}};

struct ReverbCharacter {
    float length;     // loop length: bigger rooms have longer loops
    float diffusion;  // how much the all-passes smear the echoes
    float damping;    // how fast highs fade, scaled by the Damp knob
};
constexpr ReverbCharacter kCharacters[3] = {{0.75f, 0.5f, 0.85f}, {1.45f, 0.5f, 0.75f}, {1.0f, 0.68f, 0.45f}};
constexpr float kLongest = 1.45f * 1.2f;

// Freeverb's loop lengths, in samples at 44.1 kHz. The right side is offset, so the sides differ.
constexpr int kCombs[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
constexpr int kAllpasses[4] = {556, 441, 341, 225};
constexpr int kRightOffset = 23;
constexpr int kChunk = 32;

float peakOf(const float* l, const float* r, int n) {
    float p = 0.f;
    for (int i = 0; i < n; ++i) p = std::max(p, std::max(std::fabs(l[i]), std::fabs(r[i])));
    return p;
}
}  // namespace

float delaySeconds(int sync, float freeSeconds, float bpm) {
    const double beats = kSyncBeats[std::clamp(sync, 0, kSyncCount - 1)];
    if (beats <= 0.0 || bpm <= 0.f) return freeSeconds;
    return std::min(DelayFx::kMaxSeconds, static_cast<float>(beats * 60.0 / bpm));
}

DelayFx::DelayFx() : Effect(kDelayParams) {}

void DelayFx::allocate(int /*maxBlock*/) {
    for (DelayLine& d : line_) d.allocate(static_cast<int>(sr_ * kMaxSeconds) + 2);
    time_.prepare(sr_, 80.f);  // slow, so turning the knob bends like tape instead of clicking
    time_.landing = 2.0e-7f;   // well below one sample even at the longest delay
    tone_.prepare(sr_);
    feedback_.prepare(sr_);
    mix_.prepare(sr_);
    cross_.prepare(sr_);
}

void DelayFx::clear() {
    for (DelayLine& d : line_) d.clear();
    lowpass_[0] = lowpass_[1] = 0.f;
    time_.reset();
    tone_.reset();
    feedback_.reset();
    mix_.reset();
    cross_.reset();
}

void DelayFx::process(float* l, float* r, int n, const Context& ctx) {
    gate_.set(on() ? 1.f : 0.f);
    const bool feeding = gate_.current > 0.f || gate_.target > 0.f;
    if (!feeding && !hasTail()) return;
    const float seconds = delaySeconds(choice(PSync), param(PTime), ctx.bpm);
    const float fb = param(PFb);
    const float repeats = fb < 0.01f ? 1.f : 1.f + std::ceil(std::log(1.0e-4f) / std::log(fb));
    updateTail(feeding ? peakOf(l, r, n) : 0.f, n, std::min(180.f, (seconds + 0.01f) * (1.f + repeats)) * sr_);
    render(l, r, n, ctx);
    if (!hasTail() && !feeding) clear();
}

void DelayFx::render(float* l, float* r, int n, const Context& ctx) {
    tone_.set(1.f - std::exp(-kTwoPi * std::min(param(PTone), sr_ * 0.45f) / sr_));
    time_.set(delaySeconds(choice(PSync), param(PTime), ctx.bpm) * sr_);
    feedback_.set(param(PFb));
    mix_.set(param(PMix));
    cross_.set(flag(PPing) ? 1.f : 0.f);
    for (int i = 0; i < n; ++i) {
        const float time = time_.next(), fb = feedback_.next(), mix = mix_.next(), cross = cross_.next();
        const float gate = gate_.next(), tone = tone_.next();
        for (int c = 0; c < 2; ++c) lowpass_[c] += tone * (line_[c].read(time) - lowpass_[c]);
        const float inL = l[i] * gate, inR = r[i] * gate;
        // Ping-pong feeds both sides into the left and swaps on every repeat. Crossing the feedback
        // alone does nothing here, because the track arrives with both sides equal.
        line_[0].push(lerp(inL, 0.5f * (inL + inR), cross) + fb * lerp(lowpass_[0], lowpass_[1], cross));
        line_[1].push(lerp(inR, 0.f, cross) + fb * lerp(lowpass_[1], lowpass_[0], cross));
        const float dry = 1.f - mix * gate;  // while only the tail rings, the dry sound is untouched
        l[i] = l[i] * dry + lowpass_[0] * mix;
        r[i] = r[i] * dry + lowpass_[1] * mix;
    }
}

void ReverbFx::Glide::set(float target) {
    const bool first = !smooth.primed;
    smooth.set(target);
    if (first) at = target;
}
void ReverbFx::Glide::beginChunk(int frames) {
    const float to = smooth.next();
    // Land exactly: a length between two samples would dull the sound a little on every pass.
    if (smooth.settled() && std::fabs(to - at) <= 1.0e-5f * std::max(1.f, std::fabs(to))) at = to;
    step = (to - at) / static_cast<float>(frames);
}

void ReverbFx::Loop::clear() {
    std::fill(data.begin(), data.end(), 0.f);
    pos = 0;
    lowpass = 0.f;
}
float ReverbFx::Loop::next() {
    const float samplesAgo = length.next();
    const std::size_t whole = static_cast<std::size_t>(static_cast<int>(samplesAgo));
    const std::size_t i = pos >= whole ? pos - whole : pos + data.size() - whole;
    const float between = samplesAgo - static_cast<float>(whole);
    if (between == 0.f) return data[i];
    return lerp(data[i], data[i == 0 ? data.size() - 1 : i - 1], between);
}
void ReverbFx::Loop::write(float x) {
    data[pos] = x;
    if (++pos == data.size()) pos = 0;
}

template <typename Fn>
void ReverbFx::forEachGlide(Fn&& fn) {
    for (int c = 0; c < 2; ++c) {
        for (Loop& x : comb_[c]) {
            fn(x.length);
            fn(x.feedback);
        }
        for (Loop& x : allpass_[c]) fn(x.length);
    }
    for (Glide* g : {&damping_, &diffusion_, &level_}) fn(*g);
}

ReverbFx::ReverbFx() : Effect(kReverbParams) {}

void ReverbFx::allocate(int /*maxBlock*/) {
    const float scale = kLongest * sr_ / 44100.f;
    const auto size = [&](int samples) { return static_cast<std::size_t>(static_cast<float>(samples) * scale) + 2; };
    for (int c = 0; c < 2; ++c) {
        for (int i = 0; i < 8; ++i) comb_[c][i].data.assign(size(kCombs[i] + kRightOffset), 0.f);
        for (int i = 0; i < 4; ++i) allpass_[c][i].data.assign(size(kAllpasses[i] + kRightOffset), 0.f);
    }
    used_ = false;
    forEachGlide([&](Glide& g) { g.smooth.prepare(sr_ / static_cast<float>(kChunk), 60.f); });
    pre_.allocate(static_cast<int>(sr_ * 0.2f) + 2);
    mix_.prepare(sr_);
    preDelay_.prepare(sr_, 50.f);
}

void ReverbFx::clear() {
    // Emptying the loops takes a while, and a track clears its effects whenever it wakes up.
    for (int c = 0; used_ && c < 2; ++c) {
        for (Loop& x : comb_[c]) x.clear();
        for (Loop& x : allpass_[c]) x.clear();
    }
    used_ = false;
    forEachGlide([](Glide& g) { g.smooth.reset(); });
    pre_.clear();
    mix_.reset();
    preDelay_.reset();
}

void ReverbFx::process(float* l, float* r, int n, const Context& ctx) {
    gate_.set(on() ? 1.f : 0.f);
    const bool feeding = gate_.current > 0.f || gate_.target > 0.f;
    if (!feeding && !hasTail()) return;
    updateTail(feeding ? peakOf(l, r, n) : 0.f, n, (param(PPredelay) + 0.1f + 1.5f * param(PDecay)) * sr_);
    render(l, r, n, ctx);
    if (!hasTail() && !feeding) clear();
}

/// Point every glide at the value that the knobs ask for.
void ReverbFx::aim() {
    const ReverbCharacter ch = kCharacters[choice(PType)];
    const float lengthScale = ch.length * (0.6f + 0.6f * param(PSize)) * sr_ / 44100.f;
    const float decay = param(PDecay);
    const auto length = [&](int samples) { return std::max(8.f, std::floor(static_cast<float>(samples) * lengthScale)); };
    float energy = 0.f;
    for (int c = 0; c < 2; ++c) {
        for (int i = 0; i < 8; ++i) {
            const float samples = length(kCombs[i] + c * kRightOffset);
            // Each loop loses exactly enough per pass to fall 60 dB in the Decay time.
            const float feedback = std::pow(10.f, -3.f * samples / (decay * sr_));
            comb_[c][i].length.set(samples);
            comb_[c][i].feedback.set(feedback);
            energy += feedback * feedback / 16.f;
        }
        for (int i = 0; i < 4; ++i) allpass_[c][i].length.set(length(kAllpasses[i] + c * kRightOffset));
    }
    damping_.set(param(PDamp) * ch.damping);
    diffusion_.set(ch.diffusion);
    // A longer decay piles up more echoes. Making up for half of that (in dB) lets a longer reverb
    // sound bigger without swamping the track.
    level_.set(0.28f * std::sqrt(std::sqrt(1.f - energy)));
}

void ReverbFx::render(float* l, float* r, int n, const Context&) {
    used_ = true;
    aim();
    mix_.set(param(PMix));
    preDelay_.set(std::max(1.f, param(PPredelay) * sr_));

    float* io[2] = {l, r};
    for (int i = 0; i < n; ++i) {
        if (i % kChunk == 0) forEachGlide([&](Glide& g) { g.beginChunk(std::min(kChunk, n - i)); });
        const float gate = gate_.next(), mix = mix_.next();
        const float damp = damping_.next(), diffusion = diffusion_.next(), level = level_.next();
        pre_.push(0.5f * (l[i] + r[i]) * gate);
        const float in = pre_.read(preDelay_.next());
        for (int c = 0; c < 2; ++c) {
            float sum = 0.f;
            for (Loop& x : comb_[c]) {
                const float y = x.next();
                x.lowpass = y + (x.lowpass - y) * damp;
                x.write(in + x.lowpass * x.feedback.next());
                sum += y;
            }
            sum *= level;
            for (Loop& x : allpass_[c]) {
                const float old = x.next();
                const float cell = sum + old * diffusion;
                x.write(cell);
                sum = old - cell * diffusion;
            }
            io[c][i] = io[c][i] * (1.f - mix * gate) + sum * mix;
        }
    }
}

}  // namespace synth
