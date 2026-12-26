// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

namespace synth {

/// @brief What a recording is saved as.
struct RecordFormat {
    bool wav = false;
    bool midi = false;     // only for tracks
    int bits = 24;         // 16, 24 or 32
    std::string folder{};  // empty for the usual one; may start with ~/
    bool operator==(const RecordFormat&) const = default;
};

/// @brief Return `f` with every value inside what is possible.
RecordFormat sanitized(RecordFormat f);

/// @brief What a track's Rec button records into.
struct TrackRecording {
    bool loop = true;
    RecordFormat file{};
    bool operator==(const TrackRecording&) const = default;
};

}  // namespace synth
