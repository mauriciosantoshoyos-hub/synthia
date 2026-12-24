// SPDX-License-Identifier: GPL-3.0-or-later
#include "fx/effect.h"

#include <algorithm>
#include <array>

namespace synth {

void Effect::prepare(float sampleRate, int maxBlock) {
    sr_ = sampleRate;
    gate_.prepare(sampleRate);
    allocate(maxBlock);
    reset();
}

void Effect::reset() {
    gate_.reset();
    tailLeft_ = 0;
    clear();
}

void Effect::process(float* left, float* right, int frames, const Context& ctx) {
    constexpr int kChunk = 256;
    const bool wasOff = gate_.primed && gate_.current == 0.f;
    gate_.set(on() ? 1.f : 0.f);
    if (gate_.settled() && gate_.current == 0.f) return;
    if (wasOff) clear();  // don't replay what was in the buffers when it was last switched off

    for (int start = 0; start < frames; start += kChunk) {
        const int n = std::min(kChunk, frames - start);
        float* l = left + start;
        float* r = right + start;
        if (gate_.settled()) {
            render(l, r, n, ctx);
            continue;
        }
        std::array<float, kChunk> dryL, dryR;
        std::copy(l, l + n, dryL.begin());
        std::copy(r, r + n, dryR.begin());
        render(l, r, n, ctx);
        for (int i = 0; i < n; ++i) {
            const float g = gate_.next();
            l[i] = lerp(dryL[static_cast<std::size_t>(i)], l[i], g);
            r[i] = lerp(dryR[static_cast<std::size_t>(i)], r[i], g);
        }
    }
}

void Effect::updateTail(float inputPeak, int frames, float tailSamples) {
    if (inputPeak > 1.0e-5f) tailLeft_ = static_cast<int64_t>(tailSamples);
    else tailLeft_ = std::max<int64_t>(0, tailLeft_ - frames);
}

}  // namespace synth
