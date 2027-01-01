// SPDX-License-Identifier: GPL-3.0-or-later
// The standalone program: a window, a sound card and MIDI input around the engine and panel.
#include "control/controllers.h"
#include "core/files.h"
#include "engine/audio_engine.h"
#include "gui/app.h"
#include "gui/font_data.h"
#include "gui/prefs.h"
#include "gui/theme.h"
#include "midi/midi_devices.h"
#include "presets/preset_store.h"
#include "standalone/audio_input.h"
#include "standalone/audio_output.h"
#include "standalone/display_scale.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl2.h"

#include <SDL.h>
#include <SDL_opengl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace synth;

constexpr const char* kUsage =
    "synth [--preset NAME]\n"
    "Environment: SYNTH_SCALE (display scale, such as 1.5), SYNTH_CONFIG_DIR, SYNTH_PRESET_DIR\n";

/// Say why the program can't start.
void complain(const std::string& what) {
    std::fprintf(stderr, "%s\n", what.c_str());
#if defined(_WIN32) || defined(__APPLE__)
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Synthia", what.c_str(), nullptr);  // there is no terminal
#endif
}

struct WindowCloser {
    void operator()(SDL_Window* w) const { SDL_DestroyWindow(w); }
};
using Window = std::unique_ptr<SDL_Window, WindowCloser>;

/// Return how many pixels of the screen one unit of the window's size covers: 2 on the Retina screens of a Mac.
float pixelDensity(SDL_Window* window) {
    int width = 0, pixels = 0;
    SDL_GetWindowSize(window, &width, nullptr);
    SDL_GL_GetDrawableSize(window, &pixels, nullptr);
    return width > 0 && pixels > 0 ? static_cast<float>(pixels) / static_cast<float>(width) : 1.f;
}

/// Load the built-in fonts for text `px` high and return them.
/// @param density What pixelDensity() says. Letters are drawn with that many more pixels, or they would be blurred.
Fonts loadFonts(float px, float density) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    static const ImWchar ranges[] = {0x20, 0x17F, 0x2010, 0x2044, 0x2190, 0x2193, 0x2212, 0x2212, 0x221E,
                                     0x221E, 0x2264, 0x2265, 0x25A0, 0x25A0, 0x25B6, 0x25B6, 0x25CB, 0x25CB, 0x25CF, 0x25CF, 0};
    const auto add = [&](FontData data, float size) {
        ImFontConfig c;
        c.FontDataOwnedByAtlas = false;  // it is part of the program
        c.OversampleH = c.OversampleV = density > 1.5f ? 1 : 2;
        c.RasterizerDensity = density;
        return io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data.data), static_cast<int>(data.size),
                                              std::round(size), &c, ranges);
    };
    Fonts f;
    f.px = px;
    io.FontDefault = add(interRegular(), px * 1.05f);
    f.bold = add(interSemiBold(), px * 1.12f);
    f.small = add(interRegular(), px * 0.92f);
    return f;
}

float textHeight(const UiPrefs& p, float scale) { return std::max(8.f, std::round(static_cast<float>(p.fontSize) * scale)); }

Window createWindow(const UiPrefs& prefs) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
#ifdef __APPLE__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);  // macOS has no other kind
#endif
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Rect screen{0, 0, prefs.windowWidth, prefs.windowHeight};
    SDL_GetDisplayUsableBounds(0, &screen);
    Window w(SDL_CreateWindow("Synthia", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                              std::min(prefs.windowWidth, screen.w), std::min(prefs.windowHeight, screen.h),
                              SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI));
    if (w) SDL_SetWindowMinimumSize(w.get(), 480, 360);
    return w;
}

/// Keeps notes, meters and the clock alive while there is no sound card to ask for audio.
void renderSilently(AudioEngine& engine, double seconds) {
    std::vector<float> discard(static_cast<std::size_t>(kMaxBlock) * 2);
    int frames = static_cast<int>(std::min(seconds, 0.1) * static_cast<double>(engine.sampleRate()));
    for (; frames > 0; frames -= kMaxBlock) engine.process(discard.data(), std::min(frames, kMaxBlock), nullptr, 0);
}

#ifdef SYNTH_WITH_MIDI
/// Keeps controllers and their lights up to date. Belongs to the main thread.
class ControllerLights {
public:
    /// @param midi        Says which devices are connected.
    /// @param controllers Knows their maps and what their lights should show.
    void update(const MidiInput& midi, Controllers& controllers, const MapChoices& choices) {
        const int changes = midi.changes();
        controllers.use(midi.heard(), choices);
        if (changes != changes_) {
            changes_ = changes;
            output_.refresh();
            started_.clear();
            controllers.mapper().forgetLights();
        }
        for (const std::string& device : controllers.devices()) {
            const auto messages = controllers.startMessages(device);
            if (messages.empty() || !started_.insert(device).second) continue;
            for (const auto& message : messages) output_.send(device, message);
        }
        // Cheap controllers lose messages that come in bursts. A full redraw takes a tenth of a second this way.
        constexpr std::size_t kPerFrame = 16;
        for (const DeviceMessage& m : controllers.mapper().lightChanges(kPerFrame)) output_.send(m.port, m.message);
    }
    void allOff(const ControlMapper& mapper) {
        int sent = 0;
        for (const DeviceMessage& m : mapper.allDark()) {
            output_.send(m.port, m.message);
            if (++sent % 16 == 0) SDL_Delay(10);
        }
    }

private:
    MidiOutput output_;
    std::set<std::string> started_;
    int changes_ = -1;
};
#endif

bool sameAudio(const UiPrefs& a, const UiPrefs& b) {
    return a.audioDevice == b.audioDevice && a.sampleRate == b.sampleRate && a.bufferSize == b.bufferSize;
}

/// Run the program. SDL is initialized. Returns the exit code.
int run(const std::string& presetName) {
    PanelState panel;
    panel.prefs = loadUiPrefs();
    UiPrefs saved = panel.prefs, applied = panel.prefs;
    const float scale = displayScale();
    if (panel.prefs == UiPrefs{}) {  // first start: a window of the same apparent size on any display
        panel.prefs.windowWidth = static_cast<int>(static_cast<float>(panel.prefs.windowWidth) * scale);
        panel.prefs.windowHeight = static_cast<int>(static_cast<float>(panel.prefs.windowHeight) * scale);
    }

    const Window window = createWindow(panel.prefs);
    const SDL_GLContext gl = window ? SDL_GL_CreateContext(window.get()) : nullptr;
    if (!gl) {
        complain(std::string("Can't open an OpenGL 3.3 window: ") + SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    ImGui::CreateContext();
#ifdef NDEBUG
    // Messages to programmers mean nothing to a musician. tests/test_panel.cpp looks for what this one reports.
    ImGui::GetIO().ConfigDebugHighlightIdConflicts = false;
#endif
    ImGui::GetIO().IniFilename = nullptr;  // the panel has no movable windows to remember
    ImGui_ImplSDL2_InitForOpenGL(window.get(), gl);
    ImGui_ImplOpenGL3_Init("#version 330");
    float density = pixelDensity(window.get());
    Fonts fonts = loadFonts(textHeight(panel.prefs, scale), density);
    Theme theme = makeTheme(panel.prefs.dark);
    applyStyle(theme, fonts.px);

    const auto engine = std::make_unique<AudioEngine>();
    engine->prepare(static_cast<float>(panel.prefs.sampleRate), panel.prefs.bufferSize);
    PresetStore presets(factoryPresetDir(), userPresetDir());
    presets.clear(*engine);
    engine->clock().setPlaying(!presetName.empty());  // nothing should sound before the user asks for it
    Controllers controllers(*engine, factoryMapDir(), userMapDir());
    if (!presetName.empty()) {
        const PresetResult r = presets.loadNamed(*engine, presetName);
        if (r != PresetResult::Ok) {
            panel.message = presetName + ": " + presetMessage(r);
            panel.messageUntil = 10.0;
        }
    }

    HostInfo host;
    Recorder recorder;  // before the audio output, so that it outlives it
    engine->attach(&recorder);
    AudioInput mic(*engine);
    AudioOutput audio(*engine);  // closes first, so that the microphone never feeds an engine that is being changed
    audio.open(panel.prefs);
    host.audioDevices = AudioOutput::devices();
    host.mic.devices = AudioInput::devices();
#ifdef SYNTH_WITH_MIDI
    MidiInput midi;  // declared after the engine, so its thread ends first
    const auto receive = [&](const MidiEvent& e, const std::string& device, bool plays) {
        if (!controllers.mapper().handle(e, device) && plays) engine->pushDeviceMidi(e);
    };
    if (!midi.start(receive)) host.midiProblem = midi.error();
    ControllerLights lights;
    midi.select(panel.prefs.midiDevice);
#else
    host.midiProblem = "this build has no MIDI support";
#endif

    Uint64 last = SDL_GetPerformanceCounter();
    double changedAt = 0.0;
    for (bool running = true; running;) {
        bool reopenAudio = false, reopenMic = false, byWindow = false;
        for (SDL_Event ev; SDL_PollEvent(&ev);) {
            ImGui_ImplSDL2_ProcessEvent(&ev);
            if (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_CLOSE) byWindow = true;
            // SDL says it twice when the last window is closed. By itself, this is the system that wants the program to end.
            // On macOS, it is also what Quit in the menu does.
#ifdef __APPLE__
            if (ev.type == SDL_QUIT) byWindow = true;
#else
            if (ev.type == SDL_QUIT && !byWindow) running = false;
#endif
            if (ev.type == SDL_DROPFILE && ev.drop.file) {
                panel.droppedPath = ev.drop.file;
                SDL_free(ev.drop.file);
            }
            if (ev.type == SDL_AUDIODEVICEADDED || ev.type == SDL_AUDIODEVICEREMOVED) panel.refreshDevices = true;
            if (ev.type == SDL_AUDIODEVICEREMOVED && !ev.adevice.iscapture && audio.uses(ev.adevice.which)) reopenAudio = true;
            if (ev.type == SDL_AUDIODEVICEREMOVED && ev.adevice.iscapture && mic.uses(ev.adevice.which)) reopenMic = true;
            if (ev.type == SDL_AUDIODEVICEADDED && ev.adevice.iscapture && (!mic.running() || mic.status() != panel.prefs.micDevice)) reopenMic = true;
            // Start as soon as there is a sound card at all.
            if (ev.type == SDL_AUDIODEVICEADDED && !ev.adevice.iscapture && !audio.running()) reopenAudio = true;
            // Pick the chosen device up again when it is plugged back in.
            if (ev.type == SDL_AUDIODEVICEADDED && !ev.adevice.iscapture && !panel.prefs.audioDevice.empty()) {
                const char* name = SDL_GetAudioDeviceName(static_cast<int>(ev.adevice.which), 0);
                if (name && panel.prefs.audioDevice == name && audio.status().find(name) != std::string::npos) reopenAudio = true;
            }
        }

        if (byWindow) {
            panel.closeAsked = true;
            // There may be a question to answer.
            if (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(window.get());
        }
        if (!panel.openFolder.empty()) {
            std::error_code ec;
            std::filesystem::create_directories(panel.openFolder, ec);
#ifdef __APPLE__
            const std::string address = fileUrl(panel.openFolder);
#else
            const std::string address = panel.openFolder;
#endif
            if (ec || SDL_OpenURL(address.c_str()) != 0) {
                panel.message = "The folder can't be opened: " + panel.openFolder;
                panel.messageUntil = ImGui::GetTime() + 8.0;
            }
            panel.openFolder.clear();
        }
        // The panel asks for things by changing its preferences.
        if (reopenAudio || !sameAudio(applied, panel.prefs)) {
            mic.close();  // its rate follows the output's
            audio.open(panel.prefs);
            reopenMic = true;
        }
        const bool wantsMic = engine->tracks().wantsMic();
        reopenMic = reopenMic || wantsMic != host.mic.wanted || applied.micDevice != panel.prefs.micDevice || applied.micChannel != panel.prefs.micChannel;
        if (reopenMic) {
            mic.close();
            if (wantsMic) mic.open(panel.prefs);
        }
        host.mic.wanted = wantsMic;
        host.mic.running = mic.running();
        host.mic.status = mic.status();
        host.mic.channels = mic.channels();
        if (panel.refreshDevices) {
            host.audioDevices = AudioOutput::devices();
            host.mic.devices = AudioInput::devices();
        }
        panel.refreshDevices = false;
#ifdef SYNTH_WITH_MIDI
        if (applied.midiDevice != panel.prefs.midiDevice) midi.select(panel.prefs.midiDevice);
        host.midiDevices = midi.devices();
        lights.update(midi, controllers, panel.prefs.controllerMaps);
#endif
        const bool otherScreen = density != pixelDensity(window.get());
        density = pixelDensity(window.get());
        if (applied.fontSize != panel.prefs.fontSize || applied.dark != panel.prefs.dark || otherScreen) {
            if (applied.fontSize != panel.prefs.fontSize || otherScreen) {
                fonts = loadFonts(textHeight(panel.prefs, scale), density);
                ImGui_ImplOpenGL3_DestroyFontsTexture();
                ImGui_ImplOpenGL3_CreateFontsTexture();
            }
            theme = makeTheme(panel.prefs.dark);
            applyStyle(theme, fonts.px);
        }
        applied = panel.prefs;
        host.audioRunning = audio.running();
        host.audioStatus = audio.status();

        const Uint64 now = SDL_GetPerformanceCounter();
        const double elapsed = static_cast<double>(now - last) / static_cast<double>(SDL_GetPerformanceFrequency());
        last = now;
        if (!audio.running()) renderSilently(*engine, elapsed);

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        drawPanel(panel, *engine, presets, controllers, host, theme, fonts);
        if (panel.quit) running = false;
        ImGui::Render();
        int w = 0, h = 0;
        SDL_GL_GetDrawableSize(window.get(), &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(theme.background.x, theme.background.y, theme.background.z, 1.f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window.get());

        const Uint32 flags = SDL_GetWindowFlags(window.get());
        if (!(flags & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED)))
            SDL_GetWindowSize(window.get(), &panel.prefs.windowWidth, &panel.prefs.windowHeight);
        if (flags & SDL_WINDOW_MINIMIZED) SDL_Delay(50);  // hidden windows don't wait for the display
        // Some drivers don't wait for the display at all, and would redraw as fast as a whole core can.
        const Uint64 spent = (SDL_GetPerformanceCounter() - now) * 1000 / SDL_GetPerformanceFrequency();
        if (spent < 4) SDL_Delay(static_cast<Uint32>(8 - spent));

        // Save half a second after the last change, so dragging a window doesn't write a file per frame.
        const double time = ImGui::GetTime();
        if (!(panel.prefs == applied)) changedAt = time;
        if ((time - changedAt > 0.5 || !running) && !(sanitizePrefs(panel.prefs) == saved)) {
            saved = sanitizePrefs(panel.prefs);
            if (!saveUiPrefs(saved)) std::fprintf(stderr, "Can't save %s\n", uiPrefsPath().string().c_str());
        }
    }

    audio.close();
    mic.close();
    engine->attach(nullptr);
#ifdef SYNTH_WITH_MIDI
    lights.allOff(controllers.mapper());
#endif
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DeleteContext(gl);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::string preset;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--help") == 0) {
            std::fputs(kUsage, stdout);
            return 0;
        }
        if (std::strcmp(argv[i], "--preset") == 0 && i + 1 < argc) {
            preset = argv[++i];
        } else {
            std::fprintf(stderr, "unknown or incomplete argument: %s\n%s", argv[i], kUsage);
            return 2;
        }
    }
    SDL_SetHint(SDL_HINT_APP_NAME, "Synthia");
    SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        // Without sound the panel still works and says what is wrong, so only a missing display is fatal.
        if (SDL_Init(SDL_INIT_VIDEO) != 0) {
            complain(std::string("Can't start: ") + SDL_GetError());
            return 1;
        }
    }
    const int code = run(preset);
    SDL_Quit();
    return code;
}
