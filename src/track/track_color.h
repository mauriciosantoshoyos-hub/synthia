// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace synth {

/// @brief A color as 0xRRGGBB.
using Rgb = uint32_t;

/// @brief The colors that tracks get by themselves, in this order.
///
/// They were checked for both themes: neighbors differ enough for color-blind people too, and each stands out from
/// the background of the graphs. There are as many as tracks, so one is always free. The first eight are lighter
/// than the others, because most projects need no more.
constexpr std::array<Rgb, 16> kTrackColors{0x2F80E4, 0xE8692B, 0x0AA28A, 0xB8860B, 0xDC5A96, 0x1C8F2E, 0x8468EA, 0xE5484D,
                                           0x7A5A96, 0x984800, 0xA01FD0, 0x00706F, 0x1F4DF0, 0x84786C, 0xDD40E6, 0xB80F5C};

/// @brief Return the first of kTrackColors that can be told apart from all of `taken`, or else the one that differs most.
Rgb spareColor(std::span<const Rgb> taken);

/// @brief Write a color as files have it, like "#2f80e4".
std::string colorText(Rgb color);
/// @brief Read what colorText() writes, or nothing if it is anything else.
std::optional<Rgb> parseColor(const std::string& text);

}  // namespace synth
