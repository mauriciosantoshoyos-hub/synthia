// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace synth {

/// @brief What every track needs to know about the block being rendered.
struct Context {
    float sampleRate = 48000.f;
    int blockSize = 256;
    float bpm = 120.f;
    /// True while the transport runs. Sequencers follow it; arpeggiators run on the beat regardless.
    bool playing = true;
    /// True on the first block after the transport starts, so sequencers begin at step 1.
    bool restarted = false;
    /// True while the song decides what each track plays.
    bool song = false;
    /// Position of the block's first sample in quarter notes, and how far each sample moves it.
    double beatStart = 0.0;
    double beatsPerSample = 0.0;

    void setSampleRate(float sr) { sampleRate = sr; }
};

}  // namespace synth
