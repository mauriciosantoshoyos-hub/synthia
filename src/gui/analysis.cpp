// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/analysis.h"

#include "core/dsp.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace synth {
namespace {

using Complex = std::complex<float>;

/// Radix-2 FFT. The size of `x` must be a power of two.
std::vector<Complex> fft(std::vector<Complex> x) {
    const std::size_t n = x.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const Complex turn = std::polar(1.f, -kTwoPi / static_cast<float>(len));
        for (std::size_t at = 0; at < n; at += len) {
            Complex w(1.f);
            for (std::size_t k = 0; k < len / 2; ++k, w *= turn) {
                const Complex a = x[at + k], b = x[at + k + len / 2] * w;
                x[at + k] = a + b;
                x[at + k + len / 2] = a - b;
            }
        }
    }
    return x;
}

}  // namespace

std::vector<float> scopeWindow(std::span<const float> history, std::size_t length) {
    if (history.size() < length) {
        std::vector<float> padded(length, 0.f);
        std::copy(history.begin(), history.end(), padded.end() - static_cast<std::ptrdiff_t>(history.size()));
        return padded;
    }
    const std::size_t latest = history.size() - length;
    std::size_t start = latest;
    for (std::size_t i = latest; i > 0; --i) {
        if (history[i - 1] < 0.f && history[i] >= 0.f) {
            start = i;
            break;
        }
    }
    return {history.begin() + static_cast<std::ptrdiff_t>(start),
            history.begin() + static_cast<std::ptrdiff_t>(start + length)};
}

std::vector<float> spectrumDb(std::span<const float> samples, float sampleRate, int bars, float lowHz, float highHz) {
    constexpr std::size_t size = 2048;
    std::vector<Complex> x(size);
    const std::size_t have = std::min(size, samples.size());
    for (std::size_t i = 0; i < have; ++i) {
        const float window = 0.5f - 0.5f * std::cos(kTwoPi * static_cast<float>(i) / static_cast<float>(size));
        x[i] = samples[samples.size() - have + i] * window;
    }
    const std::vector<Complex> bins = fft(std::move(x));
    const float binHz = sampleRate / static_cast<float>(size);
    std::vector<float> out;
    for (int b = 0; b < bars; ++b) {
        const auto edge = [&](int k) { return logLerp(lowHz, highHz, static_cast<float>(k) / static_cast<float>(bars)); };
        const std::size_t first = std::clamp<std::size_t>(static_cast<std::size_t>(edge(b) / binHz), 1, size / 2 - 1);
        const std::size_t last = std::clamp<std::size_t>(static_cast<std::size_t>(edge(b + 1) / binHz), first, size / 2 - 1);
        float top = 0.f;
        for (std::size_t k = first; k <= last; ++k) top = std::max(top, std::abs(bins[k]));
        out.push_back(linToDb(top * 4.f / static_cast<float>(size)));
    }
    return out;
}

}  // namespace synth
