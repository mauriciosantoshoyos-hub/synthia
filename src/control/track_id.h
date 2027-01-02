// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/final_mixer.h"

#include <optional>
#include <string>
#include <string_view>

namespace synth {

/// @brief A target's id that begins with a track, such as "voice12.mixer.level".
struct TrackId {
    int track = 0;          // counted from 0
    std::string_view rest;  // what follows the dot
};

/// @brief Take a target's id apart, or return nothing if it isn't about one certain track.
/// @param kind "voice" for a track by its number, or "slot" for a place on a controller (see ControlTargets).
inline std::optional<TrackId> trackIn(std::string_view id, std::string_view kind = "voice") {
    if (!id.starts_with(kind)) return std::nullopt;
    std::size_t at = kind.size();
    int number = 0;
    while (at < id.size() && at < kind.size() + 2 && id[at] >= '0' && id[at] <= '9') number = 10 * number + (id[at++] - '0');
    if (number < 1 || number > kMaxTracks || at >= id.size() || id[at] != '.' || id[kind.size()] == '0') return std::nullopt;
    return TrackId{number - 1, id.substr(at + 1)};
}

/// @brief Return the id of something on a track, such as "voice12.mixer.level".
inline std::string trackId(int track, std::string_view rest) { return "voice" + std::to_string(track + 1) + "." + std::string(rest); }

}  // namespace synth
