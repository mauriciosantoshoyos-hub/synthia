// SPDX-License-Identifier: GPL-3.0-or-later
#include "standalone/audio_input.h"

#include <algorithm>
#include <span>

namespace synth {

void SDLCALL AudioInput::callback(void* self, Uint8* stream, int bytes) {
    auto* in = static_cast<AudioInput*>(self);
    const float* const all = reinterpret_cast<const float*>(stream);
    const std::size_t channels = static_cast<std::size_t>(in->channels_), frames = static_cast<std::size_t>(bytes) / sizeof(float) / channels;
    for (std::size_t at = 0; at < frames;) {
        const std::size_t n = std::min(frames - at, in->mono_.size());
        for (std::size_t i = 0; i < n; ++i) in->mono_[i] = all[(at + i) * channels + static_cast<std::size_t>(in->channel_)];
        in->engine_.pushMic(std::span<const float>(in->mono_.data(), n));
        at += n;
    }
}

std::vector<std::string> AudioInput::devices() {
    std::vector<std::string> out;
    for (int i = 0; i < SDL_GetNumAudioDevices(1); ++i)
        if (const char* name = SDL_GetAudioDeviceName(i, 1)) out.emplace_back(name);
    return out;
}

/// Return how many inputs a device has, or 2 if nobody knows. nullptr stands for the system's default.
int AudioInput::inputsOf(const char* name) {
    SDL_AudioSpec spec{};
    int known = 0;
    if (name) {
#if SDL_VERSION_ATLEAST(2, 0, 16)
        for (int i = 0; i < SDL_GetNumAudioDevices(1); ++i)
            if (const char* one = SDL_GetAudioDeviceName(i, 1); one && std::string(one) == name && SDL_GetAudioDeviceSpec(i, 1, &spec) == 0) known = spec.channels;
#endif
    } else {
#if SDL_VERSION_ATLEAST(2, 24, 0)
        char* defaultName = nullptr;
        if (SDL_GetDefaultAudioInfo(&defaultName, &spec, 1) == 0) known = spec.channels;
        SDL_free(defaultName);
#endif
    }
    return known > 0 ? std::min(known, 8) : 2;
}

bool AudioInput::tryOpen(const char* name, const UiPrefs& prefs) {
    SDL_AudioSpec want{}, got{};
    want.freq = static_cast<int>(engine_.sampleRate());  // SDL converts if the device has another rate
    want.format = AUDIO_F32SYS;
    // Asking for one channel would mix a microphone with the empty second input of an interface, at half its level.
    want.channels = static_cast<Uint8>(inputsOf(name));
    want.samples = static_cast<Uint16>(prefs.bufferSize);
    want.callback = callback;
    want.userdata = this;
    device_ = SDL_OpenAudioDevice(name, 1, &want, &got, SDL_AUDIO_ALLOW_CHANNELS_CHANGE | SDL_AUDIO_ALLOW_SAMPLES_CHANGE);
    if (!device_ && want.channels != 2) {
        want.channels = 2;
        device_ = SDL_OpenAudioDevice(name, 1, &want, &got, SDL_AUDIO_ALLOW_CHANNELS_CHANGE | SDL_AUDIO_ALLOW_SAMPLES_CHANGE);
    }
    if (!device_) return false;
    channels_ = std::max<int>(1, got.channels);
    channel_ = std::clamp(prefs.micChannel, 0, channels_ - 1);
    mono_.assign(std::max<std::size_t>(64, got.samples), 0.f);
    SDL_PauseAudioDevice(device_, 0);
    return true;
}

void AudioInput::open(const UiPrefs& prefs) {
    close();
    if (!prefs.micDevice.empty() && tryOpen(prefs.micDevice.c_str(), prefs)) {
        status_ = prefs.micDevice;
        return;
    }
    if (tryOpen(nullptr, prefs)) {
        status_ = prefs.micDevice.empty() ? "System default" : "System default, because \u201C" + prefs.micDevice + "\u201D isn't there";
        return;
    }
    status_ = SDL_GetError();
}

void AudioInput::close() {
    if (device_) SDL_CloseAudioDevice(device_);  // waits for a running callback
    device_ = 0;
}

}  // namespace synth
