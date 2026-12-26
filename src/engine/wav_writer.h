// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/files.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>

namespace synth {

using WavHeader = std::array<unsigned char, 44>;

/// @brief Build the header of a WAV file that holds `dataBytes` bytes of samples.
/// @param bits 16 or 24 for whole numbers, or 32 for floating point.
inline WavHeader wavHeader(uint32_t dataBytes, uint32_t channels, uint32_t sampleRate, uint32_t bits = 32) {
    const uint32_t sample = bits / 8;
    WavHeader h{};
    const auto text = [&](std::size_t at, const char* s) { std::memcpy(h.data() + at, s, 4); };
    const auto number = [&](std::size_t at, uint32_t v, std::size_t bytes) {
        for (std::size_t i = 0; i < bytes; ++i) h[at + i] = static_cast<unsigned char>(v >> (8 * i));
    };
    text(0, "RIFF");
    number(4, 36 + dataBytes, 4);
    text(8, "WAVE");
    text(12, "fmt ");
    number(16, 16, 4);
    number(20, bits == 32 ? 3 : 1, 2);  // IEEE float or PCM
    number(22, channels, 2);
    number(24, sampleRate, 4);
    number(28, sampleRate * channels * sample, 4);
    number(32, channels * sample, 2);
    number(34, bits, 2);
    text(36, "data");
    number(40, dataBytes, 4);
    return h;
}

/// @brief Write interleaved float samples to `path`.
/// @return False when the input is empty, too long for a WAV file, or can't be written completely.
inline bool writeWav(const std::filesystem::path& path, const float* interleaved, int frames, int channels, int sampleRate) {
    if (!interleaved || frames <= 0 || channels <= 0 || sampleRate <= 0) return false;
    const uint64_t bytes = static_cast<uint64_t>(frames) * static_cast<uint64_t>(channels) * sizeof(float);
    if (bytes > std::numeric_limits<uint32_t>::max() - 36) return false;
    FILE* f = openFile(path, "wb");
    if (!f) return false;
    const WavHeader h =
        wavHeader(static_cast<uint32_t>(bytes), static_cast<uint32_t>(channels), static_cast<uint32_t>(sampleRate));
    const bool wrote = std::fwrite(h.data(), 1, h.size(), f) == h.size() &&
                       std::fwrite(interleaved, 1, static_cast<std::size_t>(bytes), f) == bytes;
    return std::fclose(f) == 0 && wrote;  // a full disk may only show up when the file closes
}

}  // namespace synth
