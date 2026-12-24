// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/dsp.h"

#include <cstddef>
#include <vector>

namespace synth {

/// @brief A ring of past samples with fractional reads.
///
/// clear() only forgets how much was written, so emptying a six-second line is free on the audio thread.
class DelayLine {
public:
    /// @brief Allocate room to look back `maxDelay` samples. Never call this on the audio thread.
    void allocate(int maxDelay) {
        std::size_t size = 4;
        while (size < static_cast<std::size_t>(maxDelay) + 4) size *= 2;
        data_.assign(size, 0.f);
        clear();
    }
    void clear() {
        write_ = 0;
        written_ = 0;
    }
    int maxDelay() const { return static_cast<int>(data_.size()) - 4; }

    void push(float x) {
        data_[write_] = x;
        write_ = (write_ + 1) & (data_.size() - 1);
        if (written_ < data_.size()) ++written_;
    }

    /// @brief Return the value from `delay` samples ago; 1 is the last value pushed.
    float read(float delay) const {
        const float d = clampf(delay, 1.f, static_cast<float>(maxDelay()));
        const std::size_t whole = static_cast<std::size_t>(d);
        return lerp(at(whole), at(whole + 1), d - static_cast<float>(whole));
    }

    /// @brief Like read(), but before enough was pushed it holds the first value instead of silence.
    ///
    /// Short modulated delays use this, so switching one on in mid-note doesn't click.
    float readHeld(float delay) const { return read(std::min(delay, static_cast<float>(std::max<std::size_t>(written_, 1)))); }

private:
    float at(std::size_t back) const {
        return back > written_ ? 0.f : data_[(write_ + data_.size() - back) & (data_.size() - 1)];
    }
    std::vector<float> data_ = std::vector<float>(4, 0.f);
    std::size_t write_ = 0;
    std::size_t written_ = 0;
};

}  // namespace synth
