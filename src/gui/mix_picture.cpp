// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/mix_picture.h"

#include "core/dsp.h"

#include <algorithm>
#include <cmath>

namespace synth {
namespace {

constexpr float kSilence = 1.0e-4f;  // -80 dB
constexpr float kAverageSeconds = 5.f;

float powerDb(float power) { return std::max(kBandFloor, 10.f * std::log10(std::max(power, 1.0e-12f))); }
float dbPower(float db) { return std::pow(10.f, 0.1f * db); }

constexpr std::array<ToneRange, kRanges> kToneRanges{{
    {"Deep bass", 0, 4, "You feel it more than you hear it: the lowest notes of a bass, and the weight of a kick drum. Small speakers don't play it at all.",
     "Play a bass an octave lower, or add a kick. A sine or a triangle wave has the most of it. Many songs do without.",
     "It eats up loudness and booms on large speakers. Turn on the high-pass of every track but the bass and the kick."},
    {"Bass", 5, 10, "Where a bass line and the body of a kick drum live. It carries the song.",
     "Add a track with a Bass preset, or turn its fader up.",
     "It covers what is above it and sounds boomy. Let only one track play here at a time, and raise the high-pass of the others."},
    {"Low mids", 11, 13, "Warmth: the low half of chords, pads and voices.",
     "Play chords or a pad around the middle of the piano, or open a low-pass that is nearly closed.",
     "Many sounds meet here, and together they get muddy. Turn this down with the EQ on the tracks that don't need it, or play a chord an octave higher."},
    {"Mids", 14, 19, "The heart of melodies, voices and most instruments. Phones and laptops play mainly this.",
     "Add a lead, keys or a voice. Without it, the music nearly vanishes on small speakers.",
     "It sounds nasal, like a telephone. Turn some tracks down, or let them play one after the other."},
    {"Presence", 20, 24, "Clearness: consonants, plucks, and the snap of a snare. The ear is most sensitive here, so a little is enough.",
     "Open a low-pass further, add some distortion, or use a sound with a hard beginning, like a pluck.",
     "It sounds harsh and is tiring to listen to. Close the low-pass a little, or turn it down with the EQ."},
    {"Highs", 25, 30, "Sparkle and air: hi-hats, cymbals, breath. It fades first when a sound is far away.",
     "Add hi-hats or some noise, or open the low-pass of one bright track.",
     "It sounds sharp and hisses. Close the low-pass on tracks with noise, or turn the hi-hats down."},
}};

Bands blend(const Bands& from, const Bands& to, float weight) {
    Bands out{};
    for (std::size_t b = 0; b < kBands; ++b) out[b] = from[b] + weight * (to[b] - from[b]);
    return out;
}

float sumPower(const Bands& levels, const ToneRange& r) {
    float sum = 0.f;
    for (int b = r.first; b <= r.last; ++b) sum += dbPower(levels[static_cast<std::size_t>(b)]);
    return sum;
}

std::string listed(const Balance& balance, Coverage which) {
    std::string out;
    for (std::size_t i = 0; i < kRanges; ++i) {
        if (balance.coverage[i] != which) continue;
        std::string name = kToneRanges[i].name;
        if (!out.empty()) name[0] = static_cast<char>(name[0] - 'A' + 'a');
        out += (out.empty() ? "" : ", ") + name;
    }
    return out;
}

}  // namespace

float bandHz(int band) { return 1000.f * std::pow(2.f, static_cast<float>(band - 17) / 3.f); }

Bands bandPowers(const Fourier& fourier, std::span<const float> left, std::span<const float> right, float sampleRate) {
    const std::size_t n = fourier.size(), have = std::min({n, left.size(), right.size()});
    // Both sides at once: one as the real part, one as the imaginary part.
    std::vector<Complex> x(n);
    const float turn = kTwoPi / static_cast<float>(n);
    for (std::size_t i = 0; i < have; ++i) {
        const float window = 0.5f - 0.5f * std::cos(turn * static_cast<float>(n - have + i));
        x[n - have + i] = Complex(left[left.size() - have + i] * window, right[right.size() - have + i] * window);
    }
    x = fourier(std::move(x));
    const float binHz = sampleRate / static_cast<float>(n);
    // The window takes away 5/8 of the power, and a sine of full scale is to give 1.
    const float scale = 32.f / (3.f * static_cast<float>(n) * static_cast<float>(n)) * 0.25f;
    Bands out{};
    const float half = std::pow(2.f, 1.f / 6.f);
    for (int b = 0; b < kBands; ++b) {
        const float low = bandHz(b) / half / binHz, high = std::min(bandHz(b) * half / binHz, static_cast<float>(n / 2 - 1));
        float sum = 0.f;
        for (std::size_t k = static_cast<std::size_t>(std::max(1.f, low)); static_cast<float>(k) < high + 0.5f; ++k) {
            // A bin covers as much as lies between its neighbors. The lowest bands have only one or two.
            const float part = std::min(high, static_cast<float>(k) + 0.5f) - std::max(low, static_cast<float>(k) - 0.5f);
            if (part > 0.f) sum += std::min(part, 1.f) * (std::norm(x[k]) + std::norm(x[n - k]));
        }
        out[static_cast<std::size_t>(b)] = sum * scale;
    }
    return out;
}

float usualDb(int band) {
    const float octaves = static_cast<float>(band - 17) / 3.f;  // from 1 kHz
    const float slope = -2.f * std::max(octaves, -3.33f);
    const float above = std::max(0.f, octaves - 2.f), below = std::max(0.f, -4.1f - octaves);
    return slope - 1.5f * above * above - 10.f * below;
}

float usualSpread(int band) {
    if (band <= 4) return 9.f;
    return band >= 25 ? 8.f : 6.f;
}

const std::array<ToneRange, kRanges>& toneRanges() { return kToneRanges; }

int rangeOf(int band) {
    for (int i = 0; i < kRanges; ++i)
        if (band <= kToneRanges[static_cast<std::size_t>(i)].last) return i;
    return kRanges - 1;
}

Balance judge(const Bands& levels) {
    Balance out;
    const float top = *std::max_element(levels.begin(), levels.end());
    if (top <= -80.f) return out;
    out.heard = true;
    // The middle of all differences. Unlike the total loudness, it isn't decided by a single loud bass. Bands without
    // any sound have no say in how loud the others should be.
    std::vector<float> differences;
    for (int b = 0; b < kBands; ++b) {
        const float level = levels[static_cast<std::size_t>(b)];
        if (level > top - 45.f) differences.push_back(level - usualDb(b));
    }
    const auto middle = differences.begin() + static_cast<std::ptrdiff_t>(differences.size() / 2);
    std::nth_element(differences.begin(), middle, differences.end());
    out.offsetDb = *middle;

    Bands usual{};
    for (int b = 0; b < kBands; ++b) usual[static_cast<std::size_t>(b)] = usualDb(b) + out.offsetDb;
    for (std::size_t i = 0; i < kRanges; ++i) {
        const ToneRange& r = kToneRanges[i];
        const float difference = powerDb(sumPower(levels, r)) - powerDb(sumPower(usual, r)), spread = usualSpread(r.first);
        out.differenceDb[i] = difference;
        out.coverage[i] = difference < -spread - 9.f ? Coverage::Empty : difference < -spread ? Coverage::Quiet : difference > spread ? Coverage::Strong : Coverage::Fine;
    }
    return out;
}

std::string balanceText(const Balance& balance) {
    if (!balance.heard) return "Press Play or hit some keys. The picture shows which frequencies your music covers, and where nothing is.";
    const std::string empty = listed(balance, Coverage::Empty), quiet = listed(balance, Coverage::Quiet), strong = listed(balance, Coverage::Strong);
    if (empty.empty() && quiet.empty() && strong.empty()) return "No gaps: every range is about as loud as in finished songs.";
    std::string out;
    const auto add = [&](const char* what, const std::string& which) {
        if (!which.empty()) out += (out.empty() ? "" : " ") + std::string(what) + which + ".";
    };
    add("Nearly empty: ", empty);
    add("Quiet: ", quiet);
    add("Strong: ", strong);
    return out + " Click a range to read what to do about it.";
}

void MixPicture::clear() {
    for (Pair& p : recent_) p = {};
    fresh_ = taped_ = quiet_ = inColumn_ = 0;
    looks_ = 0;
    due_ = kMaxTracks;
    column_ = {};
    columns_.clear();
    averageDb_.fill(kBandFloor);
    nowDb_.fill(kBandFloor);
    parts_ = partsNow_ = {};
    balance_ = {};
}

void MixPicture::follow(AudioEngine& engine) {
    const float rate = engine.sampleRate();
    columnSize_ = static_cast<std::size_t>(rate * kSeconds / static_cast<float>(kColumns));
    // The tracks come from before the mixer, so what the mixer does to them is made up for here.
    const FinalMixer& mixer = engine.tracks().mixer();
    const int count = engine.tracks().trackCount();
    std::array<FinalMixer::Gains, kMaxTracks> gains{};
    for (int v = 0; v < kMaxTracks; ++v) {
        gains[static_cast<std::size_t>(v)] = mixer.gains(v);
        audible_[static_cast<std::size_t>(v)] = !engine.muted() && v < count && mixer.audible(v, count);
    }
    audible_[kTape] = !engine.muted();
    const bool tape = engine.recorder() && engine.recorder()->playing();
    const bool live = tape || engine.clock().playing();
    MixFrame f;
    while (engine.mixTap().pop(f)) {
        add(f, gains, tape, live);
        if (fresh_ >= kHop) look(rate);
    }
    // One track in each frame. All of them at once would make the panel stutter.
    lookAtTrack(rate);
    sumUp();
}

void MixPicture::sumUp() {
    // From the parts and not from the mix itself, because a click on a switch should show at once what it does.
    for (std::size_t b = 0; b < kBands; ++b) {
        float average = 0.f, now = 0.f;
        for (std::size_t i = 0; i < kParts; ++i) {
            if (!audible_[i]) continue;
            average += parts_[i][b];
            now += partsNow_[i][b];
        }
        averageDb_[b] = powerDb(average);
        nowDb_[b] = powerDb(now);
    }
    balance_ = judge(averageDb_);
}

void MixPicture::add(const MixFrame& f, const std::array<FinalMixer::Gains, kMaxTracks>& gains, bool tape, bool live) {
    const float loudest = std::max(std::fabs(f.mix[0]), std::fabs(f.mix[1]));
    const std::size_t aSecond = columnSize_ * static_cast<std::size_t>(static_cast<float>(kColumns) / kSeconds);
    if (loudest > kSilence) {
        if (quiet_ > aSecond) looks_ = 0;  // something new begins, so the old average should not linger
        quiet_ = 0;
    } else {
        ++quiet_;
    }
    const auto keep = [](std::vector<float>& to, float x) {
        // Twice as long as needed, so that old samples have to be moved away only now and then.
        if (to.size() >= 2 * kWindow) to.erase(to.begin(), to.end() - static_cast<std::ptrdiff_t>(kWindow));
        to.push_back(x);
    };
    for (std::size_t side = 0; side < 2; ++side) {
        keep(recent_[kMaxTracks][side], f.mix[side]);
        column_.mix[side] = std::max(column_.mix[side], std::fabs(f.mix[side]));
    }
    for (std::size_t v = 0; v < kMaxTracks; ++v) {
        const float l = f.tracks[v][0] * gains[v].left, r = f.tracks[v][1] * gains[v].right;
        keep(recent_[v][0], l);
        keep(recent_[v][1], r);
        if (audible_[v]) column_.tracks[v] = std::max({column_.tracks[v], std::fabs(l), std::fabs(r)});
    }
    ++fresh_;
    taped_ += tape ? 1 : 0;
    if (++inColumn_ < columnSize_) return;
    // Pauses inside the music belong to it. After it, the picture stays, so that one can look at it in peace.
    if (live || quiet_ < aSecond) columns_.push_back(column_);
    while (columns_.size() > kColumns) columns_.pop_front();
    column_ = {};
    inColumn_ = 0;
}

void MixPicture::look(float sampleRate) {
    while (due_ < kMaxTracks) lookAtTrack(sampleRate);
    const bool tape = taped_ * 2 > fresh_, silent = quiet_ >= fresh_;
    const float passed = static_cast<float>(fresh_) / sampleRate;
    fresh_ = taped_ = 0;
    if (silent) {
        partsNow_ = {};
        return;
    }
    // In the beginning, every look counts the same. Later, the last seconds do.
    weight_ = std::max(1.f / static_cast<float>(++looks_), 1.f - std::exp(-passed / kAverageSeconds));
    const Pair& all = recent_[kMaxTracks];
    partsNow_[kTape] = tape ? bandPowers(fourier_, all[0], all[1], sampleRate) : Bands{};
    parts_[kTape] = blend(parts_[kTape], partsNow_[kTape], weight_);
    due_ = 0;
}

void MixPicture::lookAtTrack(float sampleRate) {
    if (due_ >= kMaxTracks) return;
    const Pair& own = recent_[due_];
    const auto sounds = [](const std::vector<float>& side) {
        const auto from = side.end() - static_cast<std::ptrdiff_t>(std::min(kWindow, side.size()));
        return std::any_of(from, side.end(), [](float x) { return std::fabs(x) > 0.01f * kSilence; });
    };
    partsNow_[due_] = sounds(own[0]) || sounds(own[1]) ? bandPowers(fourier_, own[0], own[1], sampleRate) : Bands{};
    parts_[due_] = blend(parts_[due_], partsNow_[due_], weight_);
    ++due_;
}

float MixPicture::share(int part, int band) const {
    return shareOfRange(part, {"", band, band, "", "", ""});
}

float MixPicture::shareOfRange(int part, const ToneRange& range) const {
    float all = 0.f, own = 0.f;
    for (int i = 0; i < kParts; ++i)
        for (int b = range.first; audible(i) && b <= range.last; ++b) {
            const float power = parts_[static_cast<std::size_t>(i)][static_cast<std::size_t>(b)];
            all += power;
            own += i == part ? power : 0.f;
        }
    return all > 0.f ? own / all : 0.f;
}

}  // namespace synth
