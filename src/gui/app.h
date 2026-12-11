// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/audio_engine.h"
#include "gui/prefs.h"

#include <string>
#include <vector>

namespace synth {

struct HostAudio {
    std::vector<std::string> devices;
    int index = 0;
    bool requestOpen = false;
    bool requestRefresh = false;
    bool running = false;
    std::string status;
};

struct HostUi {
    UiPrefs prefs;
    bool rebuildFont = false;
    bool savePrefs = false;
};

void drawApp(AudioEngine& engine, HostAudio* audio = nullptr, HostUi* ui = nullptr);

}  // namespace synth
