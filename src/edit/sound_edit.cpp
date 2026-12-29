// SPDX-License-Identifier: GPL-3.0-or-later
#include "edit/sound_edit.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <utility>

namespace synth {
namespace {

float mix(float a, float b, double t) { return static_cast<float>(static_cast<double>(a) + (static_cast<double>(b) - static_cast<double>(a)) * t); }

SoundRange clipped(const Sound& s, SoundRange r) {
    const int64_t all = soundFrames(s), from = std::clamp<int64_t>(r.from, 0, all);
    return {from, std::clamp(r.to, from, all)};
}

/// Return `frames` samples of a piece, from its sample `from` on.
SoundPiece partOfPiece(const SoundPiece& p, int64_t from, int64_t frames) {
    SoundPiece out = p;
    out.frames = frames;
    if (!p.silent) out.at = p.backwards ? p.at + p.frames - from - frames : p.at + from;
    const double all = static_cast<double>(p.frames);
    for (Ramp& r : out.ramps) r = {mix(r.from, r.to, static_cast<double>(from) / all), mix(r.from, r.to, static_cast<double>(from + frames) / all)};
    return out;
}

/// The factor at one place in a piece, without the short fades at its ends.
float gainAt(const SoundPiece& p, double place) {
    float g = p.gain;
    for (const Ramp& r : p.ramps) g *= mix(r.from, r.to, place / static_cast<double>(p.frames));
    return g;
}

/// Whether `b` goes on in the recording where `a` stops.
bool goesOn(const SoundPiece& a, const SoundPiece& b) {
    if (a.silent || b.silent) return a.silent && b.silent;
    if (a.backwards != b.backwards) return false;
    return a.backwards ? b.at + b.frames == a.at : a.at + a.frames == b.at;
}

/// The loudness that two pieces have to share where they meet, or nothing if they fit together already.
std::optional<double> meeting(const SoundPiece& a, const SoundPiece& b) {
    if (!goesOn(a, b)) return 0.0;
    const float before = gainAt(a, static_cast<double>(a.frames)), after = gainAt(b, 0.0);
    if (a.silent || std::fabs(before - after) < 1.0e-3f) return std::nullopt;
    return 0.5 * (static_cast<double>(before) + static_cast<double>(after));
}

void append(std::vector<SoundPiece>& pieces, const SoundPiece& p) {
    if (p.frames <= 0) return;
    if (!pieces.empty()) {
        SoundPiece& last = pieces.back();
        const bool alike = goesOn(last, p) && (p.silent || (last.gain == p.gain && last.ramps.empty() && p.ramps.empty()));
        if (alike) {
            if (last.backwards) last.at = p.at;
            last.frames += p.frames;
            return;
        }
    }
    pieces.push_back(p);
}

Sound joined(const Sound& a, const Sound& b) {
    Sound out = a;
    for (const SoundPiece& p : b.pieces) append(out.pieces, p);
    return out;
}

Sound silence(const Sound& like, int64_t frames) {
    Sound out{{}, like.original};
    SoundPiece p;
    p.frames = frames;
    p.silent = true;
    append(out.pieces, p);
    return out;
}

/// Return the sound with a part replaced by `change` of it.
template <typename Fn>
Sound changed(const Sound& s, SoundRange r, Fn change) {
    r = clipped(s, r);
    if (r.frames() == 0) return s;
    return joined(joined(partOf(s, {0, r.from}), change(partOf(s, r))), partOf(s, {r.to, soundFrames(s)}));
}

template <typename Fn>
Sound eachPiece(Sound s, Fn change) {
    for (SoundPiece& p : s.pieces) change(p);
    return s;
}

}  // namespace

Sound wholeSound(int64_t frames) {
    Sound s{{}, frames};
    SoundPiece p;
    p.frames = frames;
    append(s.pieces, p);
    return s;
}

int64_t soundFrames(const Sound& s) {
    int64_t n = 0;
    for (const SoundPiece& p : s.pieces) n += p.frames;
    return n;
}

bool untouched(const Sound& s) { return s == wholeSound(s.original); }

Sound partOf(const Sound& s, SoundRange r) {
    r = clipped(s, r);
    Sound out{{}, s.original};
    int64_t at = 0;
    for (const SoundPiece& p : s.pieces) {
        const int64_t from = std::max(r.from, at), to = std::min(r.to, at + p.frames);
        if (from < to) append(out.pieces, partOfPiece(p, from - at, to - from));
        at += p.frames;
    }
    return out;
}

Sound withoutPart(const Sound& s, SoundRange r) {
    return changed(s, r, [&](const Sound&) { return Sound{{}, s.original}; });
}

Sound withSilence(const Sound& s, SoundRange r) {
    return changed(s, r, [&](const Sound& part) { return silence(s, soundFrames(part)); });
}

Sound withOnly(const Sound& s, SoundRange r) {
    r = clipped(s, r);
    return withSilence(withSilence(s, {0, r.from}), {r.to, soundFrames(s)});
}

Sound withGain(const Sound& s, SoundRange r, float factor) {
    return changed(s, r, [&](const Sound& part) { return eachPiece(part, [&](SoundPiece& p) { p.gain *= p.silent ? 1.f : factor; }); });
}

Sound withFade(const Sound& s, SoundRange r, bool in) {
    return changed(s, r, [&](const Sound& part) {
        const double all = static_cast<double>(soundFrames(part));
        double at = 0.0;
        return eachPiece(part, [&](SoundPiece& p) {
            const float a = static_cast<float>(at / all), b = static_cast<float>((at + static_cast<double>(p.frames)) / all);
            if (!p.silent) p.ramps.push_back(in ? Ramp{a, b} : Ramp{1.f - a, 1.f - b});
            at += static_cast<double>(p.frames);
        });
    });
}

Sound withReversed(const Sound& s, SoundRange r) {
    return changed(s, r, [&](const Sound& part) {
        Sound out{{}, s.original};
        for (auto p = part.pieces.rbegin(); p != part.pieces.rend(); ++p) {
            SoundPiece turned = *p;
            turned.backwards = !p->silent && !p->backwards;
            for (Ramp& ramp : turned.ramps) std::swap(ramp.from, ramp.to);
            append(out.pieces, turned);
        }
        return out;
    });
}

Sound withPasted(const Sound& s, int64_t at, const Sound& part) {
    at = std::max<int64_t>(0, at);
    const Sound before = withLength(s, std::max(at, soundFrames(s)));
    return joined(joined(partOf(before, {0, at}), part), partOf(before, {at + soundFrames(part), soundFrames(before)}));
}

Sound shifted(const Sound& s, int64_t frames) {
    const int64_t all = soundFrames(s);
    if (frames >= 0) return withLength(joined(silence(s, std::min(frames, all)), s), all);
    return withLength(partOf(s, {-frames, all}), all);
}

Sound withLength(const Sound& s, int64_t frames) {
    const int64_t all = soundFrames(s);
    return frames <= all ? partOf(s, {0, frames}) : joined(s, silence(s, frames - all));
}

void renderSound(const Sound& s, int64_t from, std::span<float> out, int channels, double rate, const ReadOriginal& read) {
    std::fill(out.begin(), out.end(), 0.f);
    const std::size_t width = static_cast<std::size_t>(channels);
    const int64_t to = from + static_cast<int64_t>(out.size() / width);
    const double shortFade = std::max(1.0, 0.002 * rate);
    int64_t at = 0;
    for (std::size_t k = 0; k < s.pieces.size() && at < to; at += s.pieces[k].frames, ++k) {
        const SoundPiece& p = s.pieces[k];
        const int64_t a = std::max(from, at) - at, b = std::min(to, at + p.frames) - at;
        if (p.silent || a >= b) continue;
        const std::span<float> part = out.subspan(static_cast<std::size_t>(at + a - from) * width, static_cast<std::size_t>(b - a) * width);
        read(partOfPiece(p, a, b - a).at, part);
        if (p.backwards)
            for (std::size_t i = 0, j = part.size() / width - 1; i < j; ++i, --j)
                std::swap_ranges(part.begin() + static_cast<std::ptrdiff_t>(i * width), part.begin() + static_cast<std::ptrdiff_t>((i + 1) * width),
                                 part.begin() + static_cast<std::ptrdiff_t>(j * width));
        // The recording's own beginning and end stay as they are.
        const bool atStart = p.backwards ? p.at + p.frames == s.original : p.at == 0, atEnd = p.backwards ? p.at == 0 : p.at + p.frames == s.original;
        const std::optional<double> none, zero = 0.0;
        const std::optional<double> begin = k > 0 ? meeting(s.pieces[k - 1], p) : atStart ? none : zero;
        const std::optional<double> end = k + 1 < s.pieces.size() ? meeting(p, s.pieces[k + 1]) : atEnd ? none : zero;
        if (!begin && !end && p.ramps.empty() && p.gain == 1.f) continue;
        for (int64_t i = a; i < b; ++i) {
            const double middle = static_cast<double>(i) + 0.5;
            double g = static_cast<double>(p.ramps.empty() ? p.gain : gainAt(p, middle));
            if (begin) g = *begin + (g - *begin) * std::min(1.0, middle / shortFade);
            if (end) g = *end + (g - *end) * std::min(1.0, (static_cast<double>(p.frames) - middle) / shortFade);
            for (std::size_t c = 0; c < width; ++c) part[static_cast<std::size_t>(i - a) * width + c] *= static_cast<float>(g);
        }
    }
}

float soundPeak(const Sound& s, SoundRange r, const PeakOfOriginal& peak) {
    float loudest = 0.f;
    int64_t at = 0;
    for (const SoundPiece& p : s.pieces) {
        if (at >= r.to) break;
        const int64_t a = std::max(r.from, at) - at, b = std::min(r.to, at + p.frames) - at;
        at += p.frames;
        if (p.silent || a >= b) continue;
        const SoundPiece part = partOfPiece(p, a, b - a);
        const float gain = std::max(std::fabs(gainAt(part, 0.0)), std::fabs(gainAt(part, static_cast<double>(part.frames))));
        loudest = std::max(loudest, gain * peak(part.at, part.at + part.frames));
    }
    return loudest;
}

EditHistory newHistory(int64_t frames) { return {{wholeSound(frames)}, 0}; }

EditHistory withVersion(const EditHistory& h, Sound s) {
    if (s == h.sound()) return h;
    EditHistory out{{h.versions.begin(), h.versions.begin() + static_cast<std::ptrdiff_t>(h.now) + 1}, h.now + 1};
    out.versions.push_back(std::move(s));
    return out;
}

EditHistory undone(const EditHistory& h) { return {h.versions, h.now - (h.canUndo() ? 1 : 0)}; }

EditHistory redone(const EditHistory& h) { return {h.versions, h.now + (h.canRedo() ? 1 : 0)}; }

}  // namespace synth
