// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/dsp.h"
#include <algorithm>
#include <cstdint>
namespace synth {
struct SeqStep { bool on = false; uint8_t note = 60; uint8_t vel = 100; float gate = 0.5f; };
class Sequencer {
public:
    void setOn(bool v) { on_ = v; }
    bool on() const { return on_; }
    void setLength(int n) { length_ = std::max(1, std::min(n, 32)); }
    int length() const { return length_; }
    SeqStep& step(int i) { return steps_[static_cast<size_t>(i & 31)]; }
    const SeqStep& step(int i) const { return steps_[static_cast<size_t>(i & 31)]; }
    int position() const { return pos_; }
    void reset() { pos_ = 0; }
    // Advance one 16th (or configured) step. Returns true if a note should fire.
    bool advance(int& note, int& vel, float& gate) {
        if (!on_) return false;
        const SeqStep& s = steps_[static_cast<size_t>(pos_)];
        const bool fire = s.on;
        note = s.note; vel = s.vel; gate = s.gate;
        switch (dir_) {
            case 1: pos_ = (pos_ + length_ - 1) % length_; break; // reverse
            case 2: // ping-pong
                pos_ += ping_;
                if (pos_ >= length_) { ping_ = -1; pos_ = length_ - 2; }
                if (pos_ < 0) { ping_ = 1; pos_ = 1; }
                break;
            case 3: pos_ = static_cast<int>(rng_ = rng_ * 1664525u + 1013904223u) % length_; break;
            default: pos_ = (pos_ + 1) % length_; break;
        }
        if (pos_ < 0) pos_ = 0;
        return fire;
    }
    void setDirection(int d) { dir_ = d; }
    int direction() const { return dir_; }
private:
    SeqStep steps_[32]{};
    int length_ = 16, pos_ = 0, dir_ = 0, ping_ = 1;
    bool on_ = false;
    uint32_t rng_ = 1;
};
}  // namespace synth
