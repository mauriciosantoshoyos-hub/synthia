// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <span>
#include <string>
#include <string_view>

namespace synth {

/// @brief What the help says about one thing on the panel.
struct HelpTopic {
    /// Like a controller target without the track, for example "filters.lp.cutoff". See ControlTargets.
    std::string_view id;
    std::string_view title;
    std::string_view text;
};

/// All topics. The first one is the overview.
std::span<const HelpTopic> helpTopics();

/// @brief Return the topic for a thing on the panel, or for the part it belongs to, or nullptr.
///
/// "filters.lp.res" without a topic of its own would be explained as "filters.lp", and that as "filters".
/// @param id With or without a track in front: "voice3.osc.osc.wave" and "osc.osc.wave" are the same.
const HelpTopic* findHelp(std::string_view id);

/// @brief Return the id of a thing without the track in front.
std::string_view helpId(std::string_view id);

/// @brief Return the part that a topic belongs to, or nullptr if it is a part itself.
const HelpTopic* helpParent(const HelpTopic& topic);

}  // namespace synth
