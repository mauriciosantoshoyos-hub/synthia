// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/final_mixer.h"
#include "notes/clip_shape.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace synth {

/// @brief A keyframe of a fader: where it stands at one place in the song.
struct FaderKey {
    int at = 0;      // sixteenth notes from the beginning of the song
    float db = 0.f;
    bool operator==(const FaderKey&) const = default;
};
using FaderKeys = std::vector<FaderKey>;

/// Most keyframes of one fader.
constexpr std::size_t kMostFaderKeys = 512;
/// The last place for one: the end of the longest song.
constexpr int kLastFaderPlace = 999 * kSixteenths;

/// @brief Return the sixteenth that is nearest to a beat.
inline int faderPlace(double beat) { return std::clamp(static_cast<int>(std::lround(4.0 * beat)), 0, kLastFaderPlace); }

/// @brief Return the keyframes in order, one for each place, and inside the limits.
inline FaderKeys sanitizedKeys(const FaderKeys& keys) {
    FaderKeys all;
    for (const FaderKey& k : keys)
        if (k.at >= 0 && k.at <= kLastFaderPlace && std::isfinite(k.db)) all.push_back({k.at, std::round(10.f * clampf(k.db, kSilentDb, kMaxMixDb)) / 10.f});
    std::stable_sort(all.begin(), all.end(), [](const FaderKey& a, const FaderKey& b) { return a.at < b.at; });
    FaderKeys out;
    for (const FaderKey& k : all) {
        if (!out.empty() && out.back().at == k.at) out.back() = k;  // the later one counts
        else if (out.size() < kMostFaderKeys) out.push_back(k);
    }
    return out;
}

/// @brief Return the keyframes with one more. It replaces one that stands at its place.
inline FaderKeys withKey(FaderKeys keys, FaderKey key) {
    keys.push_back(key);
    return sanitizedKeys(keys);
}
inline FaderKeys withoutKey(FaderKeys keys, int at) {
    std::erase_if(keys, [&](const FaderKey& k) { return k.at == at; });
    return keys;
}
inline bool hasKey(const FaderKeys& keys, int at) {
    return std::any_of(keys.begin(), keys.end(), [&](const FaderKey& k) { return k.at == at; });
}

/// @brief Return where the fader stands at a beat: on a straight line between two keyframes, and still before the first
/// and after the last one. Nothing if there are no keyframes.
inline std::optional<float> levelAt(const FaderKeys& keys, double beat) {
    if (keys.empty()) return std::nullopt;
    const double at = 4.0 * beat;
    const auto next = std::upper_bound(keys.begin(), keys.end(), at, [](double place, const FaderKey& k) { return place < k.at; });
    if (next == keys.begin()) return next->db;
    const FaderKey& a = *(next - 1);
    if (next == keys.end()) return a.db;
    return lerp(a.db, next->db, static_cast<float>((at - a.at) / (next->at - a.at)));
}

/// @brief Return only those keyframes that are needed to stay within `off` decibels of the line through all of them.
inline FaderKeys thinned(const FaderKeys& keys, float off) {
    if (keys.size() < 3) return keys;
    const FaderKey first = keys.front(), last = keys.back();
    std::size_t worst = 0;
    float most = off;
    for (std::size_t i = 1; i + 1 < keys.size(); ++i) {
        const float line = lerp(first.db, last.db, static_cast<float>(keys[i].at - first.at) / static_cast<float>(last.at - first.at));
        if (const float d = std::fabs(keys[i].db - line); d > most) {
            most = d;
            worst = i;
        }
    }
    if (worst == 0) return {first, last};
    const auto middle = keys.begin() + static_cast<std::ptrdiff_t>(worst);
    FaderKeys out = thinned(FaderKeys(keys.begin(), middle + 1), off);
    const FaderKeys rest = thinned(FaderKeys(middle, keys.end()), off);
    out.insert(out.end(), rest.begin() + 1, rest.end());
    return out;
}

/// @brief Return the keyframes after the fader was moved by hand while the song played.
/// @param moved  Where it was, in order. Between its first and last place, this replaces what was there.
/// @param before Where the fader stood until then, for one that had no keyframes.
inline FaderKeys withMove(const FaderKeys& keys, const FaderKeys& moved, float before) {
    if (moved.empty()) return keys;
    const int from = moved.front().at, to = moved.back().at;
    FaderKeys out;
    for (const FaderKey& k : keys)
        if (k.at < from || k.at > to) out.push_back(k);
    // What came before must not change, so the old level is held until the move begins.
    if (from > 0) out.push_back({from - 1, levelAt(keys, (from - 1) / 4.0).value_or(before)});
    const FaderKeys line = thinned(moved, 0.4f);
    out.insert(out.end(), line.begin(), line.end());
    // Afterwards the fader goes back to its old line within a beat, if there is one.
    const bool goesOn = std::any_of(keys.begin(), keys.end(), [&](const FaderKey& k) { return k.at > to; });
    const int back = to + 4;
    if (goesOn && std::none_of(keys.begin(), keys.end(), [&](const FaderKey& k) { return k.at > to && k.at <= back; })) out.push_back({back, *levelAt(keys, back / 4.0)});
    return sanitizedKeys(out);
}

/// @brief The keyframes of one fader. The panel replaces them while the audio thread follows them.
class FaderCurve {
public:
    /// @brief Replace all keyframes. One thread at a time.
    void set(const FaderKeys& wanted) {
        const FaderKeys keys = sanitizedKeys(wanted);
        // The audio thread goes on with the old list until the new one is complete.
        const unsigned next = 1u - (live_.load(std::memory_order_relaxed) >> 16);
        for (std::size_t i = 0; i < keys.size(); ++i) lists_[next][i].store(packed(keys[i]), std::memory_order_relaxed);
        live_.store(next << 16 | static_cast<unsigned>(keys.size()), std::memory_order_release);
        ++changes_;
    }
    FaderKeys keys() const {
        const unsigned live = live_.load(std::memory_order_acquire);
        FaderKeys out;
        for (unsigned i = 0; i < (live & 0xFFFF); ++i) out.push_back(key(live, i));
        return out;
    }
    bool empty() const { return (live_.load(std::memory_order_acquire) & 0xFFFF) == 0; }
    /// Counts how often the keyframes were replaced.
    unsigned changes() const { return changes_.load(std::memory_order_relaxed); }

    /// @brief Do the same as levelAt(), without allocating.
    std::optional<float> at(double beat) const {
        const unsigned live = live_.load(std::memory_order_acquire);
        unsigned low = 0, high = live & 0xFFFF;
        if (high == 0) return std::nullopt;
        const unsigned count = high;
        const double place = 4.0 * beat;
        while (low < high) {  // find the first keyframe behind the place
            const unsigned middle = (low + high) / 2;
            if (place < key(live, middle).at) high = middle;
            else low = middle + 1;
        }
        if (low == 0) return key(live, 0).db;
        const FaderKey a = key(live, low - 1);
        if (low == count) return a.db;
        const FaderKey b = key(live, low);
        return b.at > a.at ? lerp(a.db, b.db, static_cast<float>((place - a.at) / (b.at - a.at))) : a.db;
    }

private:
    FaderKey key(unsigned live, unsigned i) const {
        const uint32_t w = lists_[live >> 16 & 1u][i].load(std::memory_order_relaxed);
        return {static_cast<int>(w & 0xFFFF), static_cast<float>(w >> 16) / 10.f + kSilentDb};
    }
    static uint32_t packed(const FaderKey& k) { return static_cast<uint32_t>(k.at) | static_cast<uint32_t>(std::lround(10.f * (k.db - kSilentDb))) << 16; }

    std::array<std::array<std::atomic<uint32_t>, kMostFaderKeys>, 2> lists_{};
    std::atomic<unsigned> live_{0};  // which list, and how long it is
    std::atomic<unsigned> changes_{0};
};

}  // namespace synth
