// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "fx/delay_line.h"
#include "fx/effect.h"

#include <vector>

namespace synth {

/// @brief Return the delay time in seconds.
/// @param sync Index into kSyncBeats; 0 uses `freeSeconds`.
/// @param bpm  Tempo that a synced time follows.
float delaySeconds(int sync, float freeSeconds, float bpm);

class DelayFx final : public Effect {
public:
    enum Param { POn, PTime, PFb, PTone, PPing, PMix, PSync, PCount };
    /// A whole note at the slowest tempo (40 BPM), plus a little.
    static constexpr float kMaxSeconds = 6.01f;
    DelayFx();
    void process(float* l, float* r, int n, const Context& ctx) override;

protected:
    void allocate(int maxBlock) override;
    void clear() override;
    void render(float* l, float* r, int n, const Context& ctx) override;

private:
    DelayLine line_[2];
    float lowpass_[2]{};
    Smoother time_{}, tone_{}, feedback_{}, mix_{}, cross_{};
};

class ReverbFx final : public Effect {
public:
    enum Param { POn, PType, PSize, PDecay, PDamp, PPredelay, PMix, PCount };
    ReverbFx();
    void process(float* l, float* r, int n, const Context& ctx) override;

protected:
    void allocate(int maxBlock) override;
    void clear() override;
    void render(float* l, float* r, int n, const Context& ctx) override;

private:
    /// A value that takes 60 ms to follow its target. It is worked out once per chunk of samples and moves in
    /// a straight line in between, because the reverb has dozens of them.
    struct Glide {
        Smoother smooth{};
        float at = 0.f, step = 0.f;
        void set(float target);
        void beginChunk(int frames);
        float next() { return at += step; }
    };
    /// A ring of past samples with an adjustable length, for the comb and all-pass filters.
    struct Loop {
        std::vector<float> data;
        std::size_t pos = 0;
        float lowpass = 0.f;
        Glide length{}, feedback{};
        void clear();
        float next();  // the sample from `length` ago
        void write(float x);
    };
    template <typename Fn>
    void forEachGlide(Fn&& fn);
    void aim();

    Loop comb_[2][8];
    Loop allpass_[2][4];
    Glide damping_{}, diffusion_{}, level_{};
    DelayLine pre_;
    Smoother mix_{}, preDelay_{};
    bool used_ = false;  // whether the loops hold anything to clear
};

}  // namespace synth
