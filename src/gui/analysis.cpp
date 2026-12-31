// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/analysis.h"

#include "core/dsp.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace synth {

Fourier::Fourier(std::size_t size) : size_(size) {
    turns_.reserve(size / 2);
    // Worked out one by one. Multiplying step by step would add up to an error that hides quiet sounds.
    for (std::size_t k = 0; k < size / 2; ++k) {
        const double angle = -2.0 * 3.14159265358979323846 * static_cast<double>(k) / static_cast<double>(size);
        turns_.emplace_back(static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle)));
    }
}

std::vector<Complex> Fourier::operator()(std::vector<Complex> x) const {
    const std::size_t n = size_;
    x.resize(n);
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    // By hand, because the operator also looks after infinities, which takes longer than the rest.
    const auto times = [](Complex c, Complex w) { return Complex(c.real() * w.real() - c.imag() * w.imag(), c.real() * w.imag() + c.imag() * w.real()); };
    std::size_t done = 1;
    if (std::countr_zero(n) % 2) {
        for (std::size_t at = 0; at < n; at += 2) {
            const Complex a = x[at], b = x[at + 1];
            x[at] = a + b;
            x[at + 1] = a - b;
        }
        done = 2;
    }
    // Two rounds at once, because going through the memory takes longer than calculating.
    for (; done < n; done *= 4) {
        const std::size_t q = done, step = n / (4 * q);
        for (std::size_t at = 0; at < n; at += 4 * q)
            for (std::size_t k = at; k < at + q; ++k) {
                const Complex first = turns_[2 * (k - at) * step], second = turns_[(k - at) * step];
                const Complex b = times(x[k + q], first), d = times(x[k + 3 * q], first);
                const Complex a0 = x[k] + b, a1 = x[k] - b;
                const Complex c0 = times(x[k + 2 * q] + d, second), c1 = times(x[k + 2 * q] - d, second);
                const Complex turned(c1.imag(), -c1.real());  // by a quarter
                x[k] = a0 + c0;
                x[k + q] = a1 + turned;
                x[k + 2 * q] = a0 - c0;
                x[k + 3 * q] = a1 - turned;
            }
    }
    return x;
}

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
    const std::vector<Complex> bins = Fourier(size)(std::move(x));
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
