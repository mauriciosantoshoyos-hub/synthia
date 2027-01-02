// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/dsp.h"
#include "core/shared.h"
#include "core/smoother.h"

namespace synth {

constexpr int kMaxTracks = 16;
/// The number of the full mix among the faders. The tracks have those before it.
constexpr int kMasterFader = kMaxTracks;
constexpr float kMaxMixDb = 6.f;

/// @brief Turn a mixer level into a gain, treating kSilentDb and below as silence.
inline float mixGain(float db) { return db <= kSilentDb ? 0.f : dbToLin(db); }

/// @brief Sums the tracks with level and pan, then keeps the result at or below full scale.
class FinalMixer {
public:
    void prepare(float sampleRate);
    void reset();
    /// @brief Mix `trackCount` stereo tracks into one interleaved stereo buffer.
    ///
    /// @param inUse How many of them belong to the sound. The rest only fade out, and their solo doesn't count.
    /// @param tape  A recording to add as it is, or nullptr. Only the limiter acts on it.
    void mix(float* interleavedStereo, const float* const* left, const float* const* right, int frames,
             int trackCount, int inUse, const float* tape = nullptr);

    void setTrackLevelDb(int v, float db) {
        if (valid(v)) levelDb_[v] = clampf(db, kSilentDb, kMaxMixDb);
    }
    void setTrackPan(int v, float pan) {
        if (valid(v)) pan_[v] = clampf(pan, -1.f, 1.f);
    }
    void setMasterDb(float db) { masterDb_ = clampf(db, kSilentDb, kMaxMixDb); }
    void setMuted(int v, bool on) {
        if (valid(v)) muted_[v] = on;
    }
    /// @brief Solo a track. While any track that plays is soloed, only soloed ones are heard.
    void setSoloed(int v, bool on) {
        if (valid(v)) soloed_[v] = on;
    }
    bool muted(int v) const { return valid(v) && muted_[v]; }
    bool soloed(int v) const { return valid(v) && soloed_[v]; }
    struct Gains {
        float left = 0.f, right = 0.f;
    };
    /// @brief Return how much of track `v` gets into the mix, from level, pan and the master. Mute and solo don't count.
    Gains gains(int v) const;
    /// @brief Report whether track `v` of `trackCount` gets through mute and solo.
    bool audible(int v, int trackCount) const;
    float trackLevelDb(int v) const { return valid(v) ? levelDb_[v].get() : 0.f; }
    float trackPan(int v) const { return valid(v) ? pan_[v].get() : 0.f; }
    float masterDb() const { return masterDb_; }
    /// @brief Read or move any fader: of a track, or of the full mix with kMasterFader.
    float faderDb(int which) const { return which == kMasterFader ? masterDb() : trackLevelDb(which); }
    void setFaderDb(int which, float db) {
        if (which == kMasterFader) setMasterDb(db);
        else setTrackLevelDb(which, db);
    }
    /// @brief Move a fader and return where it was, in one step, so that no move by somebody else gets lost.
    float exchangeFaderDb(int which, float db) {
        db = clampf(db, kSilentDb, kMaxMixDb);
        return which == kMasterFader ? masterDb_.exchange(db) : valid(which) ? levelDb_[which].exchange(db) : db;
    }
    /// True while the limiter turns the mix down audibly.
    bool limiting() const { return limiting_; }

private:
    static bool valid(int v) { return v >= 0 && v < kMaxTracks; }
    Shared<float> levelDb_[kMaxTracks]{};
    Shared<float> pan_[kMaxTracks]{};
    Shared<bool> muted_[kMaxTracks]{};
    Shared<bool> soloed_[kMaxTracks]{};
    Shared<float> masterDb_{0.f};
    Shared<bool> limiting_{false};
    Smoother gainL_[kMaxTracks]{}, gainR_[kMaxTracks]{};
    float limiter_ = 1.f;
    float recover_ = 0.f;
};

}  // namespace synth
