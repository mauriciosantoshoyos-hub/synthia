// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/dsp.h"
#include "engine/midi_event.h"
#include <algorithm>
#include <cstdint>
#include <vector>
namespace synth {
class Arpeggiator {
public:
    enum Pattern { Up, Down, UpDown, Random, AsPlayed };
    void setOn(bool v) { on_ = v; }
    bool on() const { return on_; }
    void setPattern(int p) { pattern_ = static_cast<Pattern>(clampf(static_cast<float>(p), 0, 4)); }
    int pattern() const { return static_cast<int>(pattern_); }
    void setOctaves(int o) { octaves_ = std::max(1, std::min(o, 4)); }
    int octaves() const { return octaves_; }
    void setHold(bool h) { hold_ = h; }
    bool hold() const { return hold_; }
    void reset() { idx_ = 0; dir_ = 1; rng_ = 1; }
    // notes: midi numbers currently held. Returns sounding note or -1.
    int next(const std::vector<int>& notes) {
        if (!on_ || notes.empty()) { idx_ = 0; return notes.empty() ? -1 : notes.back(); }
        std::vector<int> pool;
        for (int o = 0; o < octaves_; ++o)
            for (int n : notes) pool.push_back(n + 12 * o);
        if (pool.empty()) return -1;
        const int n = static_cast<int>(pool.size());
        switch (pattern_) {
            case Down:
                idx_ = (idx_ - 1 + n) % n;
                return pool[static_cast<size_t>(n - 1 - (idx_ % n))];
            case UpDown: {
                int i = idx_;
                idx_ += dir_;
                if (idx_ >= n) { dir_ = -1; idx_ = n - 2; }
                if (idx_ < 0) { dir_ = 1; idx_ = 1; }
                return pool[static_cast<size_t>(std::max(0, std::min(i, n - 1)))];
            }
            case Random:
                rng_ = rng_ * 1664525u + 1013904223u;
                return pool[rng_ % static_cast<unsigned>(n)];
            case AsPlayed:
                idx_ = (idx_ + 1) % n;
                return notes[static_cast<size_t>(idx_ % static_cast<int>(notes.size()))];
            case Up:
            default:
                idx_ = (idx_ + 1) % n;
                return pool[static_cast<size_t>(idx_)];
        }
    }
private:
    bool on_ = false, hold_ = false;
    Pattern pattern_ = Up;
    int octaves_ = 1, idx_ = 0, dir_ = 1;
    uint32_t rng_ = 1;
};
}  // namespace synth
