// SPDX-License-Identifier: GPL-3.0-or-later
#include "track/track_color.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace synth {
namespace {

/// How different two colors look, roughly. The eye is most sensitive to green and least to blue.
int difference(Rgb a, Rgb b) {
    const auto part = [&](int shift) { return static_cast<int>((a >> shift) & 255u) - static_cast<int>((b >> shift) & 255u); };
    return 2 * part(16) * part(16) + 4 * part(8) * part(8) + 3 * part(0) * part(0);
}
constexpr int kAlike = 9 * 28 * 28;  // about 28 of 255 in each part; no two of kTrackColors are as close

}  // namespace

Rgb spareColor(std::span<const Rgb> taken) {
    const auto nearest = [&](Rgb c) {
        int least = 1 << 30;
        for (const Rgb t : taken) least = std::min(least, difference(c, t));
        return least;
    };
    for (const Rgb c : kTrackColors)
        if (nearest(c) > kAlike) return c;
    return *std::max_element(kTrackColors.begin(), kTrackColors.end(), [&](Rgb a, Rgb b) { return nearest(a) < nearest(b); });
}

std::string colorText(Rgb color) {
    std::array<char, 16> text{};
    std::snprintf(text.data(), text.size(), "#%06x", static_cast<unsigned>(color & 0xFFFFFFu));
    return text.data();
}

std::optional<Rgb> parseColor(const std::string& text) {
    if (text.size() != 7 || text[0] != '#') return std::nullopt;
    if (!std::all_of(text.begin() + 1, text.end(), [](unsigned char c) { return std::isxdigit(c) != 0; })) return std::nullopt;
    return static_cast<Rgb>(std::stoul(text.substr(1), nullptr, 16));
}

}  // namespace synth
