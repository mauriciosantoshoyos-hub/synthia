// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/shared.h"
#include "engine/ring_buffer.h"

#include <span>

namespace synth {

/// @brief The way of the microphone's sound from its device to the engine.
///
/// The microphone and the speakers may be two devices with clocks of their own that drift apart. So a little sound
/// is always kept waiting, and if that grows or shrinks, it is read a hair faster or slower. Two devices that share a
/// clock stay sample for sample what they are.
class MicInput {
public:
    /// @brief Start over. Only while the audio thread stands still.
    /// @param block How many samples the engine renders at a time.
    void prepare(int block);

    /// @brief Bring sound. The device's thread only.
    void push(std::span<const float> mono);

    /// @brief Take the sound for the next block. Silence if there is none. Audio thread only.
    void pull(float* out, int frames);

    /// How long sound waits here on average, from the microphone to the block that gets it, in samples.
    float waiting() const { return static_cast<float>(target()) + 0.5f * static_cast<float>(inBlock_.get()); }
    /// @brief Return the loudest sample since the last call.
    float takePeak() { return peak_.exchange(0.f); }

private:
    int target() const;

    RingBuffer<float, 1u << 16> queue_;
    Shared<int> inBlock_{256};
    Shared<float> peak_{0.f};
    int block_ = 256;
    // audio thread
    bool running_ = false;
    bool correcting_ = false;
    float average_ = 0.f;
    double between_ = 0.0;  // where the next sample lies between history_[1] and history_[2]
    float history_[4]{};
    float gain_ = 0.f;
};

}  // namespace synth
