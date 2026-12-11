// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/audio_engine.h"
#include "gui/app.h"
#include "gui/theme.h"
#include "modules/oscillator.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl2.h"
#include "implot.h"

#include <SDL.h>
#include <SDL_opengl.h>

#include <cstdio>

using synth::AudioEngine;
using synth::MidiEvent;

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

int main(int, char**) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window* window = SDL_CreateWindow("Synth", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 800,
                                          SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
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
    ImGui::StyleColorsDark();
    synth::theme::apply();
    ImGui_ImplSDL2_InitForOpenGL(window, gl);
    ImGui_ImplOpenGL3_Init("#version 330");

    AudioEngine engine;
    engine.prepare(48000.f, 256);

    bool running = true;
    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            ImGui_ImplSDL2_ProcessEvent(&ev);
            if (ev.type == SDL_QUIT) running = false;
            if (ev.type == SDL_KEYDOWN && !ev.key.repeat) noteFromKey(engine, ev.key.keysym.sym, true);
            if (ev.type == SDL_KEYUP) noteFromKey(engine, ev.key.keysym.sym, false);
        }

        // Advance the engine even without an audio device so knobs and the scope live.
        float dummy[512];
        engine.process(dummy, 256, nullptr, 0);

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        synth::drawApp(engine);
        ImGui::Render();
        int w = 0, h = 0;
        SDL_GetWindowSize(window, &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(0.07f, 0.08f, 0.10f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    SDL_GL_DeleteContext(gl);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
