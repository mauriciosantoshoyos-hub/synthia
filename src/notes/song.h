// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/shared.h"
#include "notes/clip_shape.h"
#include "notes/fader_curve.h"
#include "notes/looper.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <vector>

namespace synth {

/// The longest song, in bars. More than half an hour at 120 BPM.
constexpr int kSongBars = 999;
/// What a block plays when it isn't one of the loops: the track's sequencer.
constexpr int kSongSequencer = kLoopSlots;

/// @brief A piece of the song: one track plays one of its loops, or its sequencer, for some bars.
///
/// It starts at the beginning of the loop, and repeats it for as long as the block lasts.
struct SongBlock {
    int start = 0;   // bar, counted from 0
    int length = 1;  // bars
    int source = 0;  // a loop, 0 to kLoopSlots - 1, or kSongSequencer
    ClipShape shape{};  // its fades and what else moves
    int end() const { return start + length; }
    bool operator==(const SongBlock&) const = default;
};
using SongBlocks = std::vector<SongBlock>;

/// @brief Return the bar line before or after a beat, in quarter notes. Standing on one already, it is the next one.
inline double barBefore(double beat) { return std::max(0.0, 4.0 * (std::ceil(beat / 4.0 - 1.0e-6) - 1.0)); }
inline double barAfter(double beat) { return 4.0 * (std::floor(beat / 4.0 + 1.0e-6) + 1.0); }

/// @brief Return the block that plays in a bar, or nothing.
inline std::optional<SongBlock> blockAt(const SongBlocks& lane, int bar) {
    for (const SongBlock& b : lane)
        if (bar >= b.start && bar < b.end()) return b;
    return std::nullopt;
}

/// @brief Return how many bars are free from `bar` on, until the next block or the end of the longest song.
inline int freeBars(const SongBlocks& lane, int bar) {
    if (bar < 0 || bar >= kSongBars || blockAt(lane, bar)) return 0;
    int until = kSongBars;
    for (const SongBlock& b : lane)
        if (b.start > bar) until = std::min(until, b.start);
    return until - bar;
}

inline SongBlocks without(SongBlocks lane, const SongBlock& block) {
    std::erase(lane, block);
    return lane;
}

/// Most blocks on one track.
constexpr int kSongBlocks = 128;

/// @brief Return the lane with another block in it, or nothing when it doesn't fit there.
inline std::optional<SongBlocks> withBlock(SongBlocks lane, const SongBlock& block) {
    if (block.length < 1 || freeBars(lane, block.start) < block.length || lane.size() >= kSongBlocks) return std::nullopt;
    SongBlock fitted = block;
    fitted.shape = sanitizedShape(block.shape, block.length);  // the fades of a block that was made shorter
    lane.insert(std::upper_bound(lane.begin(), lane.end(), fitted, [](const SongBlock& a, const SongBlock& b) { return a.start < b.start; }), fitted);
    return lane;
}

/// @brief Return only what can be played: in order, inside the limits, and nothing on top of something else.
inline SongBlocks sanitizedLane(const SongBlocks& lane) {
    SongBlocks out;
    for (const SongBlock& b : lane) {
        if (b.start < 0 || b.start >= kSongBars || b.source < 0 || b.source > kSongSequencer) continue;
        if (auto next = withBlock(out, {b.start, std::clamp(b.length, 1, kSongBars - b.start), b.source, b.shape})) out = std::move(*next);
    }
    return out;
}

/// @brief The blocks of one track. The panel replaces them while the audio thread plays them.
class SongLane {
public:
    /// What a track plays from some beat on.
    struct Part {
        int source = -1;     // -1 for silence
        double from = 0.0;   // where the block starts, in quarter notes
        double until = 0.0;  // when something else may begin
        ClipShape shape{};
    };

    /// @brief Replace all blocks. One thread at a time.
    void set(const SongBlocks& wanted) {
        const SongBlocks blocks = sanitizedLane(wanted);
        // The audio thread goes on with the old list until the new one is complete.
        const unsigned next = 1u - (live_.load(std::memory_order_relaxed) >> 16);
        for (std::size_t i = 0; i < blocks.size(); ++i) {
            lists_[next][i].store(packed(blocks[i]), std::memory_order_relaxed);
            shapes_[next][i].store(packedShape(blocks[i].shape), std::memory_order_relaxed);
        }
        live_.store(next << 16 | static_cast<unsigned>(blocks.size()), std::memory_order_release);
        end_ = blocks.empty() ? 0 : blocks.back().end();
    }
    SongBlocks blocks() const {
        const unsigned live = live_.load(std::memory_order_acquire);
        SongBlocks out;
        for (unsigned i = 0; i < (live & 0xFFFF); ++i) out.push_back(block(live, i));
        return out;
    }
    /// The first bar after the last block.
    int end() const { return end_; }

    /// @brief Return what plays at `beat`. Doesn't allocate.
    Part at(double beat) const {
        const unsigned live = live_.load(std::memory_order_acquire);
        Part gap{-1, 0.0, 1.0e18, {}};
        for (unsigned i = 0; i < (live & 0xFFFF); ++i) {
            const SongBlock b = block(live, i);
            const double from = 4.0 * b.start, until = 4.0 * b.end();
            // A beat that was added up from many small steps may lie a hair before the bar line it means.
            if (beat + 1.0e-6 < from) return {-1, 0.0, from, {}};
            if (beat + 1.0e-6 < until) return {b.source, from, until, b.shape};
        }
        return gap;
    }

private:
    static uint32_t packed(const SongBlock& b) {
        return static_cast<uint32_t>(b.start) | static_cast<uint32_t>(b.length) << 12 | static_cast<uint32_t>(b.source) << 24;
    }
    SongBlock block(unsigned live, unsigned i) const {
        const uint32_t w = lists_[live >> 16][i].load(std::memory_order_relaxed);
        return {static_cast<int>(w & 0xFFF), static_cast<int>(w >> 12 & 0xFFF), static_cast<int>(w >> 24), unpackedShape(shapes_[live >> 16][i].load(std::memory_order_relaxed))};
    }
    std::array<std::array<std::atomic<uint32_t>, kSongBlocks>, 2> lists_{};
    std::array<std::array<std::atomic<uint64_t>, kSongBlocks>, 2> shapes_{};
    std::atomic<unsigned> live_{0};  // which list, and how long it is
    Shared<int> end_{0};
};

/// @brief The song: a lane of blocks for each track, side by side on one timeline.
///
/// While it is on, tracks play what lies on their lanes and nothing else, and the switches of loops and
/// sequencers don't matter. Keys always play.
class Song {
public:
    static constexpr int kLanes = kMaxTracks;

    bool on() const { return on_; }
    void setOn(bool on) { on_ = on; }
    /// Whether it starts over at the end, instead of stopping there.
    bool repeats() const { return repeats_; }
    void setRepeats(bool on) { repeats_ = on; }
    /// Where Play begins, in quarter notes. The marker on the timeline stands there while nothing plays.
    double start() const { return start_; }
    void setStart(double beat) {
        // On a sixteenth, where keyframes stand too.
        if (std::isfinite(beat)) start_ = std::clamp(std::round(4.0 * beat) / 4.0, 0.0, 4.0 * (kSongBars - 1));
    }
    int startBar() const { return static_cast<int>(start_ / 4.0); }
    void setStartBar(int bar) { setStart(4.0 * bar); }

    SongLane& lane(int track) { return lanes_[static_cast<std::size_t>(std::clamp(track, 0, kLanes - 1))]; }
    const SongLane& lane(int track) const { return lanes_[static_cast<std::size_t>(std::clamp(track, 0, kLanes - 1))]; }
    /// @brief Return the keyframes of a mixer fader: of a track, or of the full mix with kMasterFader.
    FaderCurve& fader(int which) { return faders_[static_cast<std::size_t>(std::clamp(which, 0, kMasterFader))]; }
    const FaderCurve& fader(int which) const { return faders_[static_cast<std::size_t>(std::clamp(which, 0, kMasterFader))]; }
    /// Whether moving a fader makes keyframes.
    bool recordsFaders() const { return recordsFaders_; }
    void setRecordsFaders(bool on) { recordsFaders_ = on; }
    /// @brief Return the first bar after everything, counting only the first `tracks` tracks.
    int end(int tracks) const {
        int bar = 0;
        for (int t = 0; t < std::min(tracks, kLanes); ++t) bar = std::max(bar, lane(t).end());
        return bar;
    }

private:
    std::array<SongLane, kLanes> lanes_;
    std::array<FaderCurve, kMasterFader + 1> faders_;
    Shared<bool> recordsFaders_{false};
    Shared<bool> on_{false};
    Shared<bool> repeats_{false};
    Shared<double> start_{0.0};
};

}  // namespace synth
