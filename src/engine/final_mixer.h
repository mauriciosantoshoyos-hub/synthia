// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/dsp.h"
#include "core/shared.h"
#include "core/smoother.h"

namespace synth {

constexpr int kMaxVoices = 8;
/// Mixer levels at or below this count as minus infinity.
constexpr float kSilentDb = -60.f;
constexpr float kMaxMixDb = 6.f;

/// @brief Turn a mixer level into a gain, treating kSilentDb and below as silence.
inline float mixGain(float db) { return db <= kSilentDb ? 0.f : dbToLin(db); }

/// @brief Sums the voices with level and pan, then keeps the result at or below full scale.
class FinalMixer {
public:
    void prepare(float sampleRate);
    void reset();
    /// @brief Mix `voiceCount` stereo voices into one interleaved stereo buffer.
    void mix(float* interleavedStereo, const float* const* left, const float* const* right, int frames,
             int voiceCount);

    void setVoiceLevelDb(int v, float db) {
        if (valid(v)) levelDb_[v] = clampf(db, kSilentDb, kMaxMixDb);
    }
    void setVoicePan(int v, float pan) {
        if (valid(v)) pan_[v] = clampf(pan, -1.f, 1.f);
    }
    void setMasterDb(float db) { masterDb_ = clampf(db, kSilentDb, kMaxMixDb); }
    float voiceLevelDb(int v) const { return valid(v) ? levelDb_[v].get() : 0.f; }
    float voicePan(int v) const { return valid(v) ? pan_[v].get() : 0.f; }
    float masterDb() const { return masterDb_; }
    /// True while the limiter turns the mix down audibly.
    bool limiting() const { return limiting_; }

private:
    static bool valid(int v) { return v >= 0 && v < kMaxVoices; }
    Shared<float> levelDb_[kMaxVoices]{};
    Shared<float> pan_[kMaxVoices]{};
    Shared<float> masterDb_{0.f};
    Shared<bool> limiting_{false};
    Smoother gainL_[kMaxVoices]{}, gainR_[kMaxVoices]{};
    float limiter_ = 1.f;
    float recover_ = 0.f;
};

}  // namespace synth
