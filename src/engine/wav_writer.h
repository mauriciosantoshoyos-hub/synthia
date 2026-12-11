// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

namespace synth {

inline bool writeWav(const std::string& path, const float* interleaved, int frames, int channels,
                     int sampleRate) {
    if (!interleaved || frames <= 0 || channels <= 0) return false;
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;

    const int dataBytes = frames * channels * static_cast<int>(sizeof(float));
    const int sr = sampleRate;
    const int ch = channels;
    const int bps = 32;
    unsigned char hdr[44] = {};
    auto put32 = [&](int o, uint32_t v) {
        hdr[o] = static_cast<unsigned char>(v);
        hdr[o + 1] = static_cast<unsigned char>(v >> 8);
        hdr[o + 2] = static_cast<unsigned char>(v >> 16);
        hdr[o + 3] = static_cast<unsigned char>(v >> 24);
    };
    auto put16 = [&](int o, uint16_t v) {
        hdr[o] = static_cast<unsigned char>(v);
        hdr[o + 1] = static_cast<unsigned char>(v >> 8);
    };
    hdr[0] = 'R';
    hdr[1] = 'I';
    hdr[2] = 'F';
    hdr[3] = 'F';
    put32(4, 36u + static_cast<uint32_t>(dataBytes));
    hdr[8] = 'W';
    hdr[9] = 'A';
    hdr[10] = 'V';
    hdr[11] = 'E';
    hdr[12] = 'f';
    hdr[13] = 'm';
    hdr[14] = 't';
    hdr[15] = ' ';
    put32(16, 16);
    put16(20, 3);  // IEEE float
    put16(22, static_cast<uint16_t>(ch));
    put32(24, static_cast<uint32_t>(sr));
    put32(28, static_cast<uint32_t>(sr * ch * (bps / 8)));
    put16(32, static_cast<uint16_t>(ch * (bps / 8)));
    put16(34, static_cast<uint16_t>(bps));
    hdr[36] = 'd';
    hdr[37] = 'a';
    hdr[38] = 't';
    hdr[39] = 'a';
    put32(40, static_cast<uint32_t>(dataBytes));

    const bool ok = std::fwrite(hdr, 1, 44, f) == 44 &&
                    std::fwrite(interleaved, 1, static_cast<size_t>(dataBytes), f) ==
                        static_cast<size_t>(dataBytes);
    std::fclose(f);
    return ok;
}

}  // namespace synth
