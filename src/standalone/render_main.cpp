// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/audio_engine.h"
#include "engine/wav_writer.h"
#include "modules/oscillator.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using synth::AudioEngine;
using synth::MidiEvent;
using synth::Oscillator;

int main(int argc, char** argv) {
    int note = 60;
    int ms = 800;
    int wave = 1;
    int sr = 48000;
    const char* out = "note.wav";
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--note") == 0 && i + 1 < argc) note = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--ms") == 0 && i + 1 < argc) ms = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--wave") == 0 && i + 1 < argc) {
            const char* w = argv[++i];
            if (std::strcmp(w, "sine") == 0) wave = 0;
            else if (std::strcmp(w, "saw") == 0) wave = 1;
            else if (std::strcmp(w, "square") == 0) wave = 2;
            else wave = std::atoi(w);
        } else if (std::strcmp(argv[i], "--rate") == 0 && i + 1 < argc) sr = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc) out = argv[++i];
        else if (std::strcmp(argv[i], "--help") == 0) {
            std::printf("synth-render [--note 60] [--ms 800] [--wave sine|saw|square] [--rate 48000] [--out note.wav]\n");
            return 0;
        }
    }

    AudioEngine eng;
    eng.prepare(static_cast<float>(sr), 256);
    eng.voices().voice(0).osc().setParam(Oscillator::PWave, static_cast<float>(wave));

    const int framesTotal = std::max(1, ms) * sr / 1000;
    std::vector<float> stereo(static_cast<size_t>(framesTotal) * 2u);
    MidiEvent on{};
    on.status = 0x90;
    on.data1 = static_cast<uint8_t>(note);
    on.data2 = 100;
    MidiEvent off{};
    off.status = 0x80;
    off.data1 = static_cast<uint8_t>(note);

    const int block = 256;
    int done = 0;
    const int releaseAt = std::max(1, framesTotal * 3 / 4);
    bool released = false;
    while (done < framesTotal) {
        const int n = std::min(block, framesTotal - done);
        MidiEvent evs[2];
        int nev = 0;
        if (done == 0) evs[nev++] = on;
        if (!released && done >= releaseAt) {
            evs[nev++] = off;
            released = true;
        }
        eng.process(stereo.data() + static_cast<size_t>(done) * 2u, n, evs, nev);
        done += n;
    }

    if (!synth::writeWav(out, stereo.data(), framesTotal, 2, sr)) {
        std::fprintf(stderr, "failed to write %s\n", out);
        return 1;
    }
    std::printf("wrote %s (%d ms, note %d)\n", out, ms, note);
    return 0;
}
