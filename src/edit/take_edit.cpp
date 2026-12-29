// SPDX-License-Identifier: GPL-3.0-or-later
#include "edit/take_edit.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace synth {

TakePtr editedTake(const Take& original, const Sound& sound, std::string id) {
    auto take = std::make_shared<Take>(std::move(id), original.frames(), original.rate(), original.bpm());
    std::vector<float> part;
    for (int at = 0; at < take->frames(); at += static_cast<int>(part.size())) {
        part.resize(static_cast<std::size_t>(std::min(65536, take->frames() - at)));
        renderSound(sound, at, part, 1, static_cast<double>(original.rate()), [&](int64_t from, std::span<float> out) {
            for (std::size_t i = 0; i < out.size(); ++i) out[i] = original.at(static_cast<int>(from) + static_cast<int>(i));
        });
        for (std::size_t i = 0; i < part.size(); ++i) take->put(at + static_cast<int>(i), part[i]);
    }
    return take;
}

}  // namespace synth
