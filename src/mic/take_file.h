// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "mic/take.h"

#include <filesystem>
#include <vector>

namespace synth {

/// @brief What a saved track says about one of its takes. The sound is in a file with that name.
struct TakeNote {
    std::string id;
    float bpm = 120.f;
};

/// @brief Report whether `id` can be a take's name, and so a file name.
bool validTakeId(const std::string& id);

/// @brief Write takes into a folder, each as a mono WAV file named after its id. Files that are there stay, because
/// a take never changes.
/// @return False when one couldn't be written.
bool saveTakes(const std::filesystem::path& folder, const Takes& takes);

/// @brief Read takes from a folder. Those that aren't there are left out.
Takes loadTakes(const std::filesystem::path& folder, const std::vector<TakeNote>& wanted);

}  // namespace synth
