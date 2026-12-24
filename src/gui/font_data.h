// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>

namespace synth {

/// @brief A font file that is built into the program, so text looks the same on every system.
struct FontData {
    const unsigned char* data;
    std::size_t size;
};
FontData interRegular();
FontData interSemiBold();

}  // namespace synth
