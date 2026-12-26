// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "notes/looper.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace synth {

/// @brief A MIDI message or a tempo change at a place in a recording.
struct TimedMidi {
    uint64_t frame = 0;  // samples since the recording began
    uint8_t status = 0;  // 0 for a tempo change
    uint8_t data1 = 0;
    uint8_t data2 = 0;
    float bpm = 0.f;
};

/// @brief Return a standard MIDI file with one track.
/// @param events     In time order. The first one should be the tempo. Notes that never end do so at `length`.
/// @param length     Length of the recording in samples.
/// @param sampleRate Turns samples into seconds, and with the tempo into beats.
/// @param name       Name of the track.
std::vector<uint8_t> midiFile(std::span<const TimedMidi> events, uint64_t length, double sampleRate, const std::string& name);

/// @brief The notes of a MIDI file, whatever its tracks and channels are.
struct MidiNotes {
    std::vector<LoopNote> notes;  // `start` may lie past the end of any loop
    double beats = 0.0;           // length of the file in quarter notes
};
/// @brief Read a MIDI file. Returns nothing if it isn't one, or if it counts in film frames instead of beats.
std::optional<MidiNotes> readMidiNotes(std::span<const uint8_t> file);

/// @brief Notes made to fit a track's loop.
struct FittedLoop {
    int bars = 0;  // which of kLoopBars
    std::vector<LoopNote> notes;
};
/// @brief Choose the shortest loop that holds all notes. What the longest one can't hold is left out.
FittedLoop fitLoop(const MidiNotes& notes);

}  // namespace synth
