// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "edit/sound_edit.h"
#include "mic/take.h"

#include <string>

namespace synth {

/// @brief Make a take from an edited one. It is exactly as long, so that it still fits its loop.
/// @param original The take that `sound` was made from. It stays as it is.
/// @param id       The new one's name in saved files. It must never have been used.
TakePtr editedTake(const Take& original, const Sound& sound, std::string id);

}  // namespace synth
