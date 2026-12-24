// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/module.h"
#include "core/smoother.h"

namespace synth {

enum class FilterType { LowPass, HighPass, BandPass };

/// @brief Return how much a filter passes at `hz`, as a linear gain. The panel draws this curve.
/// @param cutoffHz Cutoff frequency.
/// @param res      Resonance knob, 0..1.
float filterGain(FilterType type, float hz, float cutoffHz, float res);

/// @brief Three parallel TPT/Cytomic state-variable filters: low-pass, high-pass and band-pass.
class FilterBank final : public Module {
public:
    enum Param { PLpOn, PLpCut, PLpRes, PHpOn, PHpCut, PHpRes, PBpOn, PBpCut, PBpRes, PVelOct, PCount };

    FilterBank();
    void prepare(float sampleRate, int maxBlock) override;
    void reset() override;
    void process(AudioBlock& io, const Context& ctx) override;

    void setCutoffModOct(const float* oct, int n) {
        mod_ = oct;
        modN_ = n;
    }
    /// @brief Set the note's velocity (0..1), which the Vel knob turns into octaves of cutoff.
    void setVelocity(float v01) { velocity_ = v01; }

private:
    struct Section {
        float ic1 = 0.f, ic2 = 0.f;
        Smoother cutoff{}, k{}, gain{};
        float tick(FilterType type, float x, float g, float damping);
        void clear() { ic1 = ic2 = 0.f; }
    };

    float sr_ = 48000.f;
    float velocity_ = 0.f;
    Section sections_[3];
    Smoother dry_{}, velOct_{};
    const float* mod_ = nullptr;
    int modN_ = 0;
};

}  // namespace synth
