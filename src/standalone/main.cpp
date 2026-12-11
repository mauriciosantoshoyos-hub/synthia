// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/audio_engine.h"
#include "gui/app.h"
#include "gui/theme.h"
#include "modules/oscillator.h"
#include "voice/voice.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl2.h"
#include "implot.h"

#include <SDL.h>
#include <SDL_opengl.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

using synth::AudioEngine;
using synth::HostAudio;
using synth::HostUi;
using synth::MidiEvent;

struct AudioOut {
    AudioEngine* eng = nullptr;
    SDL_AudioDeviceID id = 0;
    SDL_AudioSpec got{};
};

static void SDLCALL audioCallback(void* userdata, Uint8* stream, int len) {
    auto* a = static_cast<AudioOut*>(userdata);
    int frames = len / static_cast<int>(sizeof(float) * 2);
    auto* out = reinterpret_cast<float*>(stream);
    std::memset(stream, 0, static_cast<size_t>(len));
    if (!a->eng) return;
    while (frames > 0) {
        const int n = std::min(frames, synth::kMaxBlock);
        a->eng->process(out, n, nullptr, 0);
        out += n * 2;
        frames -= n;
    }
}

static void listPlaybackDevices(HostAudio& host) {
    host.devices.clear();
    host.devices.emplace_back("Default");
    const int n = SDL_GetNumAudioDevices(0);
    for (int i = 0; i < n; ++i) {
        const char* name = SDL_GetAudioDeviceName(i, 0);
        host.devices.emplace_back(name ? name : "(unnamed)");
    }
    if (host.index < 0 || host.index >= static_cast<int>(host.devices.size())) host.index = 0;
}

static void closePlayback(AudioOut& io) {
    if (io.id) {
        SDL_PauseAudioDevice(io.id, 1);
        SDL_CloseAudioDevice(io.id);
        io.id = 0;
    }
}

static bool openPlayback(AudioOut& io, HostAudio& host) {
    closePlayback(io);
    SDL_AudioSpec want{};
    want.freq = 48000;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 256;
    want.callback = audioCallback;
    want.userdata = &io;
    const char* name = nullptr;
    if (host.index > 0 && host.index < static_cast<int>(host.devices.size()))
        name = host.devices[static_cast<size_t>(host.index)].c_str();
    io.id = SDL_OpenAudioDevice(name, 0, &want, &io.got,
                                SDL_AUDIO_ALLOW_FREQUENCY_CHANGE | SDL_AUDIO_ALLOW_SAMPLES_CHANGE);
    if (!io.id) {
        host.running = false;
        host.status = SDL_GetError();
        return false;
    }
    if (io.got.format != AUDIO_F32SYS || io.got.channels != 2) {
        closePlayback(io);
        host.running = false;
        host.status = "device is not stereo float32";
        return false;
    }
    io.eng->prepare(static_cast<float>(io.got.freq), io.got.samples);
    SDL_PauseAudioDevice(io.id, 0);
    host.running = true;
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%d Hz · %d", io.got.freq, io.got.samples);
    host.status = buf;
    return true;
}

static void noteFromKey(AudioEngine& eng, SDL_Keycode key, bool down) {
    int n = -1;
    switch (key) {
        case SDLK_z: n = 60; break;
        case SDLK_x: n = 62; break;
        case SDLK_c: n = 64; break;
        case SDLK_v: n = 65; break;
        case SDLK_b: n = 67; break;
        case SDLK_n: n = 69; break;
        case SDLK_m: n = 71; break;
        case SDLK_q:
            if (down) eng.panic();
            return;
        case SDLK_SPACE:
            if (down) eng.clock().setPlaying(!eng.clock().playing());
            return;
        case SDLK_COMMA:
            if (down) {
                auto& o = eng.voices().selected().osc();
                o.setParam(synth::Oscillator::POctave, o.param(synth::Oscillator::POctave) - 1.f);
            }
            return;
        case SDLK_PERIOD:
            if (down) {
                auto& o = eng.voices().selected().osc();
                o.setParam(synth::Oscillator::POctave, o.param(synth::Oscillator::POctave) + 1.f);
            }
            return;
        default:
            return;
    }
    MidiEvent e{};
    e.status = down ? 0x90 : 0x80;
    e.data1 = static_cast<uint8_t>(n);
    e.data2 = down ? 100 : 0;
    eng.pushMidi(e);
}

static void rebuildFont(int px) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    ImFontConfig cfg;
    cfg.SizePixels = static_cast<float>(std::clamp(px, synth::UiPrefs::kFontMin, synth::UiPrefs::kFontMax));
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    cfg.PixelSnapH = true;
    io.Fonts->AddFontDefault(&cfg);
    ImGui_ImplOpenGL3_DestroyDeviceObjects();
    ImGui_ImplOpenGL3_CreateDeviceObjects();
}

int main(int, char**) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_AUDIO) != 0) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window* window = SDL_CreateWindow("Synth", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1600, 1000,
                                          SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GLContext gl = SDL_GL_CreateContext(window);
    SDL_GL_MakeCurrent(window, gl);
    SDL_GL_SetSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    static std::string iniPath;
    {
        std::error_code ec;
        auto dir = synth::configDir();
        std::filesystem::create_directories(dir, ec);
        iniPath = (dir / "imgui.ini").string();
    }
    ImGui::GetIO().IniFilename = iniPath.c_str();
    HostUi ui;
    ui.prefs = synth::loadUiPrefs();
    ImGui::StyleColorsDark();
    synth::theme::apply(ui.prefs.dark, ui.prefs.fontSize);
    ImGui_ImplSDL2_InitForOpenGL(window, gl);
    ImGui_ImplOpenGL3_Init("#version 330");
    rebuildFont(ui.prefs.fontSize);

    AudioEngine engine;
    engine.prepare(48000.f, 256);

    AudioOut io;
    io.eng = &engine;
    HostAudio host;
    listPlaybackDevices(host);
    openPlayback(io, host);

    bool running = true;
    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            ImGui_ImplSDL2_ProcessEvent(&ev);
            if (ev.type == SDL_QUIT) running = false;
            if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                const bool skip = ImGui::GetIO().WantTextInput ||
                                  (ev.key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI));
                if (!skip) noteFromKey(engine, ev.key.keysym.sym, true);
            }
            if (ev.type == SDL_KEYUP) {
                const bool skip = ImGui::GetIO().WantTextInput ||
                                  (ev.key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI));
                if (!skip) noteFromKey(engine, ev.key.keysym.sym, false);
            }
        }

        if (host.requestRefresh) {
            listPlaybackDevices(host);
            host.requestRefresh = false;
        }
        if (host.requestOpen) {
            openPlayback(io, host);
            host.requestOpen = false;
        }
        if (!io.id) {
            float dummy[512];
            engine.process(dummy, 256, nullptr, 0);
        }

        if (ui.rebuildFont) {
            rebuildFont(ui.prefs.fontSize);
            ui.rebuildFont = false;
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        synth::drawApp(engine, &host, &ui);
        ImGui::Render();
        if (ui.savePrefs) {
            synth::saveUiPrefs(ui.prefs);
            ui.savePrefs = false;
        }
        int w = 0, h = 0;
        SDL_GL_GetDrawableSize(window, &w, &h);
        glViewport(0, 0, w, h);
        const auto& bg = synth::theme::colors().bg;
        glClearColor(bg.x, bg.y, bg.z, 1.f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
    }

    closePlayback(io);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    SDL_GL_DeleteContext(gl);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
