// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/audio_engine.h"
#include "gui/prefs.h"

#include <SDL.h>

#include <string>
#include <vector>

namespace synth {

/// @brief The microphone. Owns the SDL device whose callback feeds the engine.
///
/// It is open only while a track wants it, so that nobody has to wonder why the microphone is on.
class AudioInput {
public:
    explicit AudioInput(AudioEngine& engine) : engine_(engine) {}
    AudioInput(const AudioInput&) = delete;
    AudioInput& operator=(const AudioInput&) = delete;
    ~AudioInput() { close(); }

    /// @brief Close the current device and open the one in `prefs`, or the system's default if that fails.
    void open(const UiPrefs& prefs);
    void close();
    bool running() const { return device_ != 0; }
    /// @brief Report whether `id`, from an SDL device-removed event, is the device in use.
    bool uses(SDL_AudioDeviceID id) const { return device_ == id; }
    /// What is running, or why nothing is.
    const std::string& status() const { return status_; }
    /// How many inputs the device has: 2 or more for many USB interfaces.
    int channels() const { return channels_; }
    static std::vector<std::string> devices();

private:
    static void SDLCALL callback(void* self, Uint8* stream, int bytes);
    static int inputsOf(const char* name);
    bool tryOpen(const char* name, const UiPrefs& prefs);

    AudioEngine& engine_;
    SDL_AudioDeviceID device_ = 0;
    std::string status_;
    int channels_ = 1;
    int channel_ = 0;            // the one that is listened to
    std::vector<float> mono_{};  // only the callback uses it while the device is open
};

}  // namespace synth
