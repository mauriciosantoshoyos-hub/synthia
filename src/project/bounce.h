// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/audio_engine.h"
#include "mic/take.h"

#include <array>
#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

namespace synth {

using TrackSet = std::array<bool, kMaxTracks>;

/// @brief One run through the music, from its beginning to its end, that ends up in files.
struct BouncePass {
    bool song = false;            // play the timeline; otherwise one round of loops and patterns
    int bars = 1;
    TrackSet loops{}, patterns{};  // what plays, when it isn't the song
    TrackSet tracks{};             // the tracks that get files
    bool mix = false;              // whether the full mix gets one
};

/// @brief Work out how to turn the music into files.
///
/// If there is a song, it is played once. Otherwise everything that is switched on is played, for as long as the
/// longest loop or pattern takes. A track that isn't heard in that, but has a loop or a pattern, gets a run of
/// its own. A track that has neither gets no files.
/// @param wanted The tracks to save.
/// @param mix    Whether to save the full mix.
std::vector<BouncePass> bouncePasses(AudioEngine& eng, const TrackSet& wanted, bool mix);

/// @brief Return about how many bytes the sound files will have, without what rings on after the end.
double bounceBytes(const std::vector<BouncePass>& passes, double bpm, double sampleRate, int bits);

/// @brief Where the files of a bounce go.
struct BounceFiles {
    std::array<std::filesystem::path, kMaxTracks> tracks;  // without the ending
    std::array<std::string, kMaxTracks> titles;            // for the MIDI files
    std::filesystem::path mix;                             // without the ending
    bool sound = true;                                     // false for MIDI alone
    int bits = 32;
};

enum class BounceResult { Ok, Cancelled, WriteFailed };
struct BounceReport {
    BounceResult result = BounceResult::Ok;
    TrackSet clipped{};  // tracks that got louder than a file with 16 or 24 bits can hold
};

/// @brief Render the music into WAV and MIDI files, as fast as the computer can.
///
/// It uses an engine of its own, so it may run on any thread while the user goes on playing. All files of a run
/// have the same length and line up. Track files have the sound of the track before the mixer, as with Rec.
/// Each file gets its name when it is complete. A mic track has no notes, so it gets no MIDI file.
/// @param setup    The music, from dumpSetup().
/// @param takes    The takes that it names.
/// @param progress Goes from 0 to 1.
/// @param cancel   Set it to true to stop soon.
BounceReport bounce(const std::string& setup, const Takes& takes, float sampleRate, const std::vector<BouncePass>& passes, const BounceFiles& files,
                    std::atomic<float>& progress, const std::atomic<bool>& cancel);

}  // namespace synth
