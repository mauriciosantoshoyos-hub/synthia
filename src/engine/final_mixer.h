// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/dsp.h"

namespace synth {

constexpr int kMaxVoices = 8;

class FinalMixer {
public:
    void reset();
    void mix(float* interleavedStereo, const float* const* left, const float* const* right, int frames,
             int voiceCount);
    void setVoiceLevelDb(int v, float db) { if (v >= 0 && v < kMaxVoices) levelDb_[v] = clampf(db, -90.f, 6.f); }
    void setVoicePan(int v, float pan) { if (v >= 0 && v < kMaxVoices) pan_[v] = clampf(pan, -1.f, 1.f); }
    void setMasterDb(float db) { masterDb_ = clampf(db, -90.f, 6.f); }
    float voiceLevelDb(int v) const { return (v >= 0 && v < kMaxVoices) ? levelDb_[v] : 0.f; }
    float voicePan(int v) const { return (v >= 0 && v < kMaxVoices) ? pan_[v] : 0.f; }
    float masterDb() const { return masterDb_; }
    bool limiting() const { return limiting_; }

private:
    float levelDb_[kMaxVoices]{};
    float pan_[kMaxVoices]{};
    float masterDb_ = 0.f;
    float gr_ = 1.f;
    bool limiting_ = false;
};

}  // namespace synth
