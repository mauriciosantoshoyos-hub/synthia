// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cmath>
#include <cstdint>

namespace synth {

// Step rates shared by the arpeggiator and sequencer. Presets store the index, so only append.
inline constexpr const char* kStepRateNames[] = {"1/4",  "1/4T",  "1/8",  "1/8T",
                                                 "1/16", "1/16T", "1/32", "1/32T"};
inline constexpr double kStepRateBeats[] = {1.0,  2.0 / 3.0, 0.5,   1.0 / 3.0,
                                            0.25, 1.0 / 6.0, 0.125, 1.0 / 12.0};
inline constexpr int kStepRateCount = 8;
inline constexpr int kDefaultStepRate = 4;

// Times for synced effects. Index 0 means "not synced". Presets store the index, so only append.
inline constexpr const char* kSyncNames[] = {"Free", "1/32", "1/16T", "1/16", "1/16.", "1/8T", "1/8", "1/8.",
                                             "1/4T", "1/4",  "1/4.",  "1/2T", "1/2",   "1/2.", "1/1"};
inline constexpr double kSyncBeats[] = {0.0,       0.125, 1.0 / 6.0, 0.25,      0.375, 1.0 / 3.0, 0.5, 0.75,
                                        2.0 / 3.0, 1.0,   1.5,       4.0 / 3.0, 2.0,   3.0,       4.0};
inline constexpr int kSyncCount = 15;

/// @brief Return when step `k` of an endless grid starts, in quarter notes.
/// @param k      Step number, counted from beat 0.
/// @param length Length of one step in quarter notes.
/// @param swing  How late every second step is, as a fraction of a step (0.33 is a triplet feel).
inline double gridBeat(int64_t k, double length, double swing) {
    return (static_cast<double>(k) + ((k & 1) ? swing : 0.0)) * length;
}

/// @brief Return the first grid step that starts at or after `beat`. Parameters as for gridBeat.
inline int64_t firstGridStep(double beat, double length, double swing) {
    int64_t k = static_cast<int64_t>(std::floor(beat / length)) - 1;
    while (gridBeat(k, length, swing) < beat) ++k;
    return k;
}

}  // namespace synth
