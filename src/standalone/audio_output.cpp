// SPDX-License-Identifier: GPL-3.0-or-later
#include "standalone/audio_output.h"

#include <chrono>
#include <cstdio>

namespace synth {

void SDLCALL AudioOutput::callback(void* self, Uint8* stream, int bytes) {
    auto* out = static_cast<AudioOutput*>(self);
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    out->engine_.process(reinterpret_cast<float*>(stream), bytes / static_cast<int>(2 * sizeof(float)), nullptr, 0, now);
}

std::vector<std::string> AudioOutput::devices() {
    std::vector<std::string> out;
    for (int i = 0; i < SDL_GetNumAudioDevices(0); ++i)
        if (const char* name = SDL_GetAudioDeviceName(i, 0)) out.emplace_back(name);
    return out;
}

bool AudioOutput::tryOpen(const char* name, const UiPrefs& prefs) {
    SDL_AudioSpec want{}, got{};
    want.freq = prefs.sampleRate;
    want.format = AUDIO_F32SYS;  // SDL converts to whatever the card needs
    want.channels = 2;
    want.samples = static_cast<Uint16>(prefs.bufferSize);
    want.callback = callback;
    want.userdata = this;
    device_ = SDL_OpenAudioDevice(name, 0, &want, &got, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE | SDL_AUDIO_ALLOW_SAMPLES_CHANGE);
    if (!device_) return false;
    engine_.prepare(static_cast<float>(got.freq), got.samples);
    char text[80];
    std::snprintf(text, sizeof text, "%g kHz  ·  %d samples, %.1f ms", got.freq / 1000.0, static_cast<int>(got.samples),
                  static_cast<double>(engine_.latencyMs()));
    status_ = text;
    SDL_PauseAudioDevice(device_, 0);
    return true;
}

void AudioOutput::open(const UiPrefs& prefs) {
    close();
    if (!prefs.audioDevice.empty() && tryOpen(prefs.audioDevice.c_str(), prefs)) return;
    if (tryOpen(nullptr, prefs)) {
        if (!prefs.audioDevice.empty()) status_ += "  ·  using the default output, \u201C" + prefs.audioDevice + "\u201D isn't there";
        return;
    }
    status_ = SDL_GetError();
    engine_.prepare(static_cast<float>(prefs.sampleRate), prefs.bufferSize);
}

void AudioOutput::close() {
    if (device_) SDL_CloseAudioDevice(device_);  // waits for a running callback
    device_ = 0;
}

}  // namespace synth
