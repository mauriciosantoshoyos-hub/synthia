// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/audio_engine.h"
#include "gui/prefs.h"

#include <SDL.h>

#include <string>
#include <vector>

namespace synth {

/// @brief The sound card. Owns the SDL device whose callback runs the engine.
class AudioOutput {
public:
    explicit AudioOutput(AudioEngine& engine) : engine_(engine) {}
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;
    ~AudioOutput() { close(); }

    /// @brief Close the current device and open the one in `prefs`, or the system's default if that fails.
    void open(const UiPrefs& prefs);
    void close();
    bool running() const { return device_ != 0; }
    /// @brief Report whether `id`, from an SDL device-removed event, is the device in use.
    bool uses(SDL_AudioDeviceID id) const { return device_ == id; }
    /// What is running, or why nothing is.
    const std::string& status() const { return status_; }
    static std::vector<std::string> devices();

private:
    static void SDLCALL callback(void* self, Uint8* stream, int bytes);
    bool tryOpen(const char* name, const UiPrefs& prefs);
    AudioEngine& engine_;
    SDL_AudioDeviceID device_ = 0;
    std::string status_;
};

}  // namespace synth
