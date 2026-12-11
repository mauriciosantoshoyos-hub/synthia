// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/context.h"
#include "core/dsp.h"
namespace synth {
class Clock {
public:
    void setBpm(float b) { bpm_ = clampf(b, 40.f, 240.f); }
    float bpm() const { return bpm_; }
    void setPlaying(bool p) { playing_ = p; if (p) {} }
    bool playing() const { return playing_; }
    void reset() { phase_ = 0; }
    // Advance and return true on each 1/32-note tick (swing applied by callers).
    int advance32(int frames, float sr, bool* ticks, int maxTicks) {
        if (!playing_ || bpm_ <= 0) return 0;
        const double samplesPer32 = (60.0 / bpm_) * sr / 8.0;  // quarter=4, 32nd=8 per quarter
        int n = 0;
        for (int i = 0; i < frames && n < maxTicks; ++i) {
            phase_ += 1.0;
            if (phase_ >= samplesPer32) {
                phase_ -= samplesPer32;
                ticks[n++] = true;
            }
        }
        return n;
    }
    double phase() const { return phase_; }
private:
    float bpm_ = 120;
    bool playing_ = true;
    double phase_ = 0;
};
}  // namespace synth
