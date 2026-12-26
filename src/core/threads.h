// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace synth {

/// @brief Ask the system to run this thread before ordinary ones, because sound waits for it. It may say no.
void raiseThreadPriority();
/// @brief Let everything else go before this thread.
void lowerThreadPriority();

}  // namespace synth
