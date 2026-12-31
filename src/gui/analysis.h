// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <complex>
#include <cstddef>
#include <span>
#include <vector>

namespace synth {

using Complex = std::complex<float>;

/// @brief A fast Fourier transform of one size, which must be a power of two.
class Fourier {
public:
    explicit Fourier(std::size_t size);
    std::size_t size() const { return size_; }
    std::vector<Complex> operator()(std::vector<Complex> x) const;

private:
    std::size_t size_;
    std::vector<Complex> turns_{};
};

/// @brief Cut a window out of recent audio that starts where the wave rises through zero.
///
/// Starting at the same point of the wave every time makes the scope stand still.
/// @param history Recent samples, oldest first.
/// @param length  How many samples to show.
std::vector<float> scopeWindow(std::span<const float> history, std::size_t length);

/// @brief Return the spectrum in decibels (0 = a full-scale sine), in `bars` bands spaced like hearing.
/// @param samples Recent audio; the newest 2048 samples are used.
/// @param lowHz, highHz The range that the bars span.
std::vector<float> spectrumDb(std::span<const float> samples, float sampleRate, int bars, float lowHz, float highHz);

}  // namespace synth
