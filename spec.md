# Synth spec

A multitimbral software synthesizer with 1–8 voices (2 by default), written in C++ for Linux (Guix, X11).
Each voice is a self-contained mono synth with its own settings, note sources and effects.
The design reference is the "Synth UI" canvas and the "Simple synth routing" whiteboard.

---

## 1. Goals

- Play from a MIDI keyboard with low enough latency to feel responsive (target ≤ 10 ms buffer).
- 1–8 independent voices (a setting, 2 by default), each with its own sound, routed by MIDI channel.
- Voices render in parallel across CPU cores, so 8 voices with all effects run on a laptop (ThinkPad X1).
- Every module from the design: oscillator, noise, mixer, three filters, amp, envelope, two LFOs, ten effects, arpeggiator, 32-step sequencer, presets, final mixer.
- Plugin versions (VST3, CLAP, LV2) built from the same core, in Phase 8.
- A desktop panel matching the design, with live graphs and an output scope, built alongside each module rather than at the end.

### Non-goals (for now)

- Windows or macOS builds.
- Packaging for other distributions (Guix is the target).
- Polyphony inside a voice (each voice plays one note at a time).

---

## 2. Stack

| Part | Choice | Notes |
|---|---|---|
| Language | C++20 (a plain subset) | Classes, `std::array`, templates where they help. No exceptions, allocation or locks in the audio path. |
| Build | CMake + GCC | Release builds with `-O2 -march=native`. |
| Audio I/O | RtAudio (ALSA, optional JACK) | Callback-based output stream. `miniaudio` is a single-header alternative. |
| MIDI | RtMidi | Reads ALSA MIDI on its own thread. |
| Plugins | DPF (DISTRHO Plugin Framework, ISC) | Phase 8. Builds VST3, CLAP and LV2 from one plugin class. |
| GUI | Dear ImGui on SDL2 + OpenGL 3 (standalone); on DPF's OpenGL window (plugins) | Immediate-mode, redraws every frame. Add-ons: `imgui-knobs` for knobs, ImPlot for graphs and the scope. |
| Presets | JSON with `nlohmann/json` | One file per preset, holding every voice. |
| Tests | Catch2 or doctest | Plus `libsndfile` (or `dr_wav`) for render tests. |
| Packaging and dev environment | Guix: `guix.scm` package definition | `guix shell -D -f guix.scm` gives the development environment; `guix build -f guix.scm` builds and tests the package. Use Guix's own packages for libraries it has (SDL2, ALSA, JACK, RtAudio, RtMidi, ImGui, nlohmann-json, Catch2, as available); vendor the rest in `third_party/`. See section 6a. |

## 3. Architecture

```
MIDI in ──► Voice manager ──► Voice 1 ──┐
              (route by        Voice 2 ──┤
               channel or        ...     ├──► Final mixer ──► Audio engine ──► sound card
               round robin)    Voice N ──┘      (voice levels and pan,
                               N = 1–8,          master, limiter)
                               rendered in parallel
```

Each **Voice** contains, in signal order:

```
Arp / Sequencer ──► note + gate
                       │
   Oscillator ─┐       ▼
               ├─► Mixer ─► LP / HP / BP (parallel) ─► Amp ─► 10 effects (series) ─► Voice out
   Noise ──────┘
   Modulation:  LFO 1 → pitch   LFO 2 → filter cutoff, amp volume   Envelope → amp volume
```

### Rules

- **The engine is a library.** `synth_core` holds all DSP, voices, note sources and presets, and knows nothing about RtAudio, RtMidi, SDL or DPF. It takes MIDI events and a block size, and returns audio. The standalone app and the plugins are thin front ends around it, so no phase paints itself into a corner.
- **The GUI talks to the engine only through parameters and messages,** never by touching engine objects, so the same panel code runs in the standalone app and inside a DAW.
- **Parameter IDs are stable** once released, because DAWs save automation and projects by ID.
- **Threads:** audio (RtAudio callback, or the host's audio thread in a plugin), a pool of voice workers, MIDI, GUI (main thread). Only the audio thread and the voice workers touch DSP state.
- **Voice count is a setting (1–8).** Voices live in a fixed array of 8, preallocated at startup; changing the count only turns voices on or off, never allocates. Inactive and silent voices cost nothing.
- **Parallel voice rendering.** Voices share nothing until the final mixer, so each block they render in parallel:
  - A pool of worker threads (up to cores − 1, at most 7) is created at startup, never during playback, and runs at real-time priority where the system allows (`SCHED_FIFO` with rtkit or the `audio` group).
  - Each block, the audio thread publishes the block's work, workers claim voices with an atomic counter, render into their voice's own buffer, and the audio thread renders voices too, then waits on an atomic counter (spin briefly, then yield). No mutexes, condition variables or allocation in this path.
  - The final mixer sums the voice buffers on the audio thread after all voices finish.
  - Below a threshold (e.g. 2 active voices or small blocks), render on the audio thread alone, since waking workers costs more than it saves.
  - In a plugin, the DAW may already run tracks on other cores, so the worker count is a setting there (default: half the cores).
  - Each voice's output is identical whether rendered serially or in parallel (tested).
- **Block processing.** The audio callback asks the final mixer for one buffer; each voice renders a block of that size.
- **Mono, then stereo.** Oscillator → noise → mixer → filters → amp run in **mono**. At the start of the effects chain the signal is copied to two channels, and every effect is stereo in, stereo out. Each voice therefore outputs **stereo**, and the final mixer pans and sums stereo voices.
- **No allocation, locks or system calls in the audio callback.** Preallocate every buffer (delay lines, reverb) at startup for the largest buffer size and sample rate. The GUI and MIDI threads send changes through single-producer, single-consumer lock-free ring buffers that the callback drains at the start of each block.
- **Visual data flows back** the same way: the audio thread writes scope samples and levels into a lock-free ring buffer; the GUI reads it each frame.
- **All playing state lives in the Voice.** No globals. Oscillator phase, filter memory, envelope stage and effect buffers belong to the voice instance.
- **Parameters are smoothed** (one-pole, about 5 ms) to avoid clicks when knobs move.
- **One `Module` interface.** Each module implements `process(AudioBlock& io, const Context&)`, `reset()` and `prepare(sampleRate, maxBlock)`. `AudioBlock` holds 1 or 2 channel pointers and a frame count: sound-path modules take mono blocks, effects take stereo blocks. Each module exposes a table of `ParamInfo` (id, name, min, max, default, unit, curve, automatable), so the GUI, presets and plugin parameters are generated from it.

---

## 4. Module reference

Ranges and defaults are decisions for v1; change them here if they don't sound right. **Where the design files (whiteboard, UI mockup) differ from this spec, this spec wins.**

**Knob curves:** frequencies and times use logarithmic knobs; levels in % are linear; gains are in dB. Every parameter has an `automatable` flag (see Phase 8).

### Note input

| Module | Parameters |
|---|---|
| MIDI input (shared) | Device; routing: by MIDI channel (default) or round robin; channel N → voice N |
| Voice manager | Voice count 1–8 (default 2); in round robin, steals the oldest note when all are busy |
| Sequencer (per voice) | On/off; 32 steps; per step: on, note (0–127), velocity (1–127), gate (10–100% of a step); length 1–32 steps; rate 1/4, 1/8, 1/16, 1/32 (+ triplets); direction: forward, reverse, ping-pong, random; swing 0–75%; patterns saved per voice |
| Arpeggiator (per voice) | On/off; pattern: up, down, up-down, random, as played; rate 1/4–1/32 (+ triplets); octaves 1–4; gate 10–100%; swing 0–75%; hold (latch) |
| Clock (shared) | Tempo 40–240 BPM (standalone: internal, with play/stop; plugin: follows the host's tempo and transport). Sequencers and arps of all voices use it. |

**How note sources combine (per voice):**

```
MIDI notes ──┐
             ├──► held-note set ──► Arpeggiator (if on) ──► mono note logic ──► Voice
Sequencer ───┘    (both merged)       or straight through
```

- Keyboard and sequencer notes are merged into one set of held notes. The sequencer acts like a second pair of hands: each step "holds" its note for its gate length.
- **Arp on:** it plays through the held-note set. So a sequenced pattern can be arpeggiated, and playing over a running sequence adds notes to the arp.
- **Arp off:** mono note logic picks from the held-note set.
- **Mono note logic:** last note wins; releasing it returns to the most recent note still held. **Trigger mode:** Retrigger (default; every new note restarts the envelope) or Legato (overlapping notes change pitch without restarting it). **Glide** 0–2 s (default 0), applied only to overlapping notes in Legato mode.

**MIDI expression (per voice, on that voice's channel):**

| Message | Effect |
|---|---|
| Velocity | Scales amp level by velocity sensitivity 0–100% (default 50%); also moves filter cutoff by 0 to +4 octaves (default 0; one "Vel" knob in the Filters group header, applied to all active filters) |
| Pitch bend | ±0–12 semitones (default ±2) |
| Mod wheel (CC1) | Scales LFO 1 depth from 0 to 100% of its setting (default: when no mod wheel has been seen, LFO 1 runs at full depth) |
| Sustain pedal (CC64) | Holds released notes in the held-note set until the pedal lifts |
| All notes off (CC123), All sound off (CC120) | Silence the voice; also a Panic button in the GUI |
| Aftertouch, other CCs | Ignored in v1 |

### Sound path (per voice, mono)

The voice is **mono from the oscillator to the amp**, and **stereo from the start of the effects chain** (section 3).

| Module | Parameters |
|---|---|
| Oscillator | Wave: sine, saw, square (PolyBLEP saw and square); pitch from note, 20 Hz–20 kHz; octave −2…+2; fine ±100 cents |
| Noise | On/off; color: white, pink, brown. (Its level is set in the mixer.) |
| Mixer | Oscillator level 0–100% (default 80%); noise level 0–100% (default 0%) |
| Filters | Low-pass, high-pass and band-pass from one state-variable filter (TPT/Cytomic SVF) per voice section, each with on/off, cutoff 20 Hz–20 kHz and resonance 0–100% (Q 0.5–20). Active filters run in parallel; their outputs are summed and scaled by 1/N, where N is the number of active filters. **All three off:** the mixer signal passes straight through to the amp. |
| Amp | Gain −24 to +12 dB (default 0). This is the voice's level as part of its sound and is saved with it; mix balance between voices is in the final mixer. Envelope, velocity and LFO 2 act here. |
| Envelope (ADSR → amp) | Attack 1 ms–5 s, decay 1 ms–5 s, sustain 0–100%, release 1 ms–10 s. Attack rises on a slightly convex curve; decay and release are exponential (analog-style). |
| LFO 1 → pitch | On/off; sine, triangle, square; rate 0.1–20 Hz; depth 0–1200 cents (default 10); free-running, shared phase for the voice |
| LFO 2 → cutoff and volume | On/off; sine, triangle, square; rate 0.1–20 Hz; cutoff depth 0–4 octaves (exponential), applied equally to all active filters; volume depth 0–100% (multiplies amp level) |

### Effects (per voice, stereo, in this order, each with on/off)

| # | Effect | Parameters | Stereo behaviour |
|---|---|---|---|
| 1 | Distortion | Mode: soft (tanh), hard (clip), fuzz (asymmetric); drive 0–100% (0 to +36 dB into the shaper, output level-compensated); tone 500 Hz–12 kHz (low-pass after the shaper); mix 0–100%. 2× oversampling. | Same on both channels |
| 2 | Bitcrusher | Sample rate 0.5–48 kHz; bit depth 1–16; mix 0–100% | Same on both channels |
| 3 | Compressor | Threshold −60–0 dB; ratio 1:1–20:1; attack 0.1–100 ms; release 10–1000 ms; knee 0–12 dB (default 6); makeup 0–24 dB. Peak detection, stereo-linked. | Linked |
| 4 | EQ | Low shelf: 20–500 Hz, ±12 dB. Mid peak: 100 Hz–10 kHz, ±12 dB, Q 0.3–10. High shelf: 1–20 kHz, ±12 dB. RBJ biquads. | Same on both channels |
| 5 | Chorus | Rate 0.1–5 Hz; depth 0–100% (up to ±10 ms around a 15 ms delay); mix 0–100% | L/R modulated 90° apart (widens) |
| 6 | Flanger | Rate 0.05–5 Hz; depth 0–100% (up to 5 ms); feedback −95% to +95%; mix 0–100% | L/R 90° apart |
| 7 | Phaser | Stages 4/8/12; rate 0.05–5 Hz; depth 0–100%; feedback 0–95%; mix 0–100% | L/R 90° apart |
| 8 | Tremolo | Shape sine/square; rate 1–20 Hz (or tempo-synced 1/4–1/32); depth 0–100% | Same on both channels |
| 9 | Delay | Time: free 1 ms–2 s, or synced 1/32–1/1 with dotted and triplet; feedback 0–95%; tone 500 Hz–20 kHz (one-pole low-pass in the feedback path); ping-pong on/off; mix 0–100% | Ping-pong alternates L/R |
| 10 | Reverb | Type room/hall/plate (presets for size and diffusion); size 0–100%; decay 0.1–20 s; damping 0–100%; pre-delay 0–200 ms; mix 0–100%. Freeverb-style to start. | Stereo (decorrelated L/R) |

Bypassed effects cost no CPU. Delay and reverb tails keep ringing after the note ends and after the effect is switched off (the tail finishes, then the effect stops processing).

### Output

| Module | Parameters |
|---|---|
| Voice output (display only) | Scope, spectrum and level meter per voice; no controls |
| Final mixer | For each active voice: level −inf to +6 dB (default 0) and pan L–R; master level −inf to +6 dB; a soft limiter on the master output to prevent clipping (with a "limiting" light) |
| Audio engine | Sample rate 44.1 or 48 kHz; buffer 64–1024 samples; shows latency (buffer ÷ rate); worker threads (auto or 1–7); shows CPU load per core |
| Presets | Previous/next, a dropdown list of all presets, Save, Save as (with a name), Rename, Delete, and Init. A preset stores the voice count, every voice (sound, effects, arp and sequencer patterns) and the final mixer. |

---

## 5. Project layout

```
synth/
  CMakeLists.txt
  guix.scm          # package definition, also the dev environment
  .guix-channel     # optional, if published as a channel (Phase 7)
  data/             # synth.desktop, icon, starter presets
  src/
    engine/   audio_engine.{h,cpp}  final_mixer.{h,cpp}  ring_buffer.h
    core/     module.h  param.{h,cpp}  smoother.h  context.h
    voice/    voice.{h,cpp}  voice_manager.{h,cpp}
    midi/     midi_input.{h,cpp}
    modules/  oscillator  noise  mixer  svf_filter  amp  envelope  lfo
    fx/       distortion  bitcrusher  compressor  eq  chorus  flanger
              phaser  tremolo  delay  reverb
    notes/    arpeggiator  sequencer  clock
    presets/  preset_store.{h,cpp}
    gui/      app.{h,cpp}  widgets.{h,cpp}  panels/  graphs.{h,cpp}  theme.{h,cpp}
    standalone/ main.cpp  (RtAudio + RtMidi + SDL front end)
    plugin/   SynthPlugin.cpp  SynthUI.cpp  DistrhoPluginInfo.h  (DPF front end)
  third_party/  imgui/  imgui-knobs/  implot/  json/  dpf/
  presets/
  tests/
```

## 6. Phases

Each phase ends with something you can run and hear. Don't start the next one until the current one passes its checks.

**GUI grows with the engine.** Every module is finished only when it has three things: the DSP, its panel in the GUI (knobs, switches, mode buttons) and its graph. Phase 1 builds the window shell and the shared widgets; each later phase adds the panels for the modules it builds, in the place the design gives them.

**Definition of done for any module:**
- DSP works and passes its unit test.
- Its panel is in the window, colored by type, with every parameter from section 4.
- Its graph is drawn and follows the knobs.
- Moving its controls never causes dropouts.

### Phase 1: One voice makes sound, with the GUI shell

- CMake project with an `install` target, and a `guix.scm` package definition (section 6a) that builds it. Day-to-day work happens inside `guix shell -D -f guix.scm`.
- Audio engine with an RtAudio output stream at 48 kHz.
- MIDI input on one channel.
- One Voice with oscillator (sine, saw, square), ADSR envelope and amp.
- **GUI shell:** Dear ImGui window (SDL2 + OpenGL 3) with the top bar (engine sample rate, buffer and latency; preset area as a placeholder), the shared MIDI bar, and the voice panel with the signal-flow area.
- **Shared widgets:** knob (wrapping `imgui-knobs`, with value, unit and double-click reset), on/off switch, mode buttons, graph widget (ImPlot, drawing a curve from a function), module card with type color, and the signal and modulation arrows (ImGui draw list).
- **Parameter binding:** knobs are generated from each module's `params`; changes go through the change queue to the audio thread.
- **Panels:** oscillator (with waveform graph), envelope (with ADSR graph), amp.
- **Output scope and level meter,** fed from the audio thread through a ring buffer, so every later phase can be checked by eye as well as by ear.

**Done when:** `guix build -f guix.scm` succeeds from a clean checkout; playing the keyboard gives clean notes with no clicks or crackles at a 256-sample buffer; turning the oscillator, envelope and amp knobs changes the sound and graphs live; CPU stays under 25% of one core with the window open.

### Phase 2: Shaping the sound

- Noise generator and mixer.
- State-variable filter with low-pass, high-pass and band-pass in parallel, each with on/off.
- LFO 1 → pitch, LFO 2 → cutoff and volume.
- Parameter smoothing.
- **Panels:** noise (texture graph), mixer, the filter group (a response curve each, resonance bump included), LFO 1 and LFO 2 (waveform graphs), with signal and modulation arrows.
- **Spectrum** added to the output panel.

**Done when:** a cutoff sweep from the panel is smooth, the LFOs audibly modulate their targets, the filter curves match what you hear, and nothing clicks when a value changes.

### Phase 3: Multiple voices

- Fixed array of 8 voices with a voice-count setting (1–8, default 2).
- VoiceManager with MIDI-channel routing (channel N → voice N) and round robin as an option.
- Final mixer with per-voice and master levels.
- Mono last-note-wins priority inside each voice.
- **GUI:** voice-count selector (1–8) in the top bar, one voice tab per active voice (the voice panel shows the selected voice's settings), routing choice in the MIDI bar, final mixer bar with level and pan for each voice and the master limiter light, per-voice output scope, Panic button.
- MIDI expression from section 4: velocity, pitch bend, mod wheel, sustain pedal, all-notes-off. GUI: velocity sensitivity on the Amp card and the velocity-to-cutoff "Vel" knob in the Filters group header.
- Rendering is still single-threaded here; parallel rendering comes in Phase 4, once the effects make it matter.

**Done when:** with the count set to 8, eight different sounds play at once from eight channels; switching tabs shows each voice's own settings; changing the count while playing causes no clicks or dropouts.

### Phase 4: Effects

- Effect base class with on/off and bypass.
- **GUI first:** the effects chain in the signal flow and the full-width "Effect controls" section. Then each effect brings its own card and graph.
- Build in this order: distortion (shaping curve), EQ (frequency curve with band handles), delay (echo taps), reverb (decay tail), compressor (transfer curve), chorus, flanger, phaser (modulation waves), tremolo (volume pulse), bitcrusher (stepped wave).
- Profile after each one with `perf`; keep a per-module CPU budget.
- **Parallel voice rendering** (section 3): worker pool, atomic work claiming, serial fallback.
- **GUI:** worker-thread setting and per-core CPU load display in the audio engine area.

**Done when:** all ten work per voice, each with its card and graph; on the ThinkPad X1 (on battery too), 8 voices running all effects at a 256-sample buffer play for 10 minutes without dropouts; and parallel output matches serial output sample for sample. If that fails, optimize the slowest effect (often reverb), or share delay and reverb after the final mixer, and note the decision.

### Phase 5: Note sources

- Arpeggiator per voice.
- 32-step sequencer per voice with per-step note, velocity and gate.
- Shared tempo clock that both use, and the note-source merging from section 4 (keyboard + sequencer → held notes → arp or mono logic), with Retrigger/Legato and glide.
- **Panels:** arpeggiator card (patterns, rate, octaves, gate, swing, hold) and sequencer card in the voice panel. Every sequencer setting is a real control: on/off, play/stop, BPM, length, rate, direction, swing, pattern save/load, plus the step grid with note names and the step editor (on, note, velocity, gate). Trigger mode and glide sit with the envelope.

**Done when:** the arp and sequencer stay in time with each other for several minutes, steps can be edited while playing, and switching patterns doesn't drop notes.

### Phase 6: Presets

- JSON save and load (`nlohmann/json`) for the voice count, every voice and the final mixer.
- Preset browser from section 4: previous/next, dropdown list, Save, Save as, Rename, Delete, Init.
- Ten starter presets.
- **GUI:** the preset browser in the top bar replaces the placeholder; loading a preset updates every knob and graph.

**Done when:** saving, quitting, relaunching and loading reproduces the same sound and the same panel.

### Phase 7: Polish

- Animated signal flow (optional).
- Keyboard shortcuts, tooltips with parameter ranges, double-click to reset a knob.
- Final pass on colors, fonts and spacing in the ImGui theme; graph performance at 60 fps without affecting audio.
- **Finish the Guix package:** desktop entry and icon, starter presets installed to `share/synth/presets`, license fields for every vendored library, and optionally a personal Guix channel so it installs with `guix install synth`.

**Done when:** the panel matches the design, an hour of playing gives no dropouts, and `guix install` (from the file or the channel) puts a working synth in the application menu.

### Phase 8: Plugins (VST3, CLAP, LV2)

- Add DPF and a `plugin/` front end around `synth_core`: one plugin class for audio and MIDI, one UI class that hosts the existing ImGui panel in DPF's OpenGL window.
- **MIDI:** take notes from the host; MIDI-channel routing to voices works as in the standalone app.
- **Parameters:** expose a **curated, fixed** set to the host, never every setting:
  - For **all 8 voices, always** (so the list never changes with the voice count): mixer levels, filter on/off, cutoff and resonance, amp gain, envelope ADSR, LFO rates and depths, each effect's on/off and mix, and the main knobs listed for each effect in section 4. Final mixer levels, pans and master.
  - **Not exposed** (kept in the plugin state only): sequencer steps and patterns, arp patterns, routing, voice count, waveform and mode choices, preset name.
  - Roughly 60 parameters per voice, about 500 in total. Parameters use stable IDs of the form `v{voice}.{module}.{param}` (e.g. `v3.lp.cutoff`), hashed to a fixed number for formats that need integers; the mapping is frozen once released.
- **State:** the host saves and restores the synth's full state (the same JSON as presets) with the project.
- **Tempo:** the arpeggiator and sequencer follow the host's tempo and transport when running as a plugin.
- **Builds:** VST3, CLAP and LV2 from the same code; the standalone app keeps working.
- **Guix package:** also installs the plugins to `lib/vst3`, `lib/clap` and `lib/lv2`.

**Done when:** the synth loads in Ardour (LV2), Reaper (VST3 and CLAP) and one more host; automation, saved projects and host tempo sync all work; the panel opens, resizes and closes cleanly in each; and the plugins pass validators (`pluginval` for VST3, `clap-validator` for CLAP, `lv2lint` for LV2).

---

## 6a. Guix package

The synth is packaged for Guix from Phase 1, and the package stays buildable at the end of every phase.

**`guix.scm`** in the repository root returns a package:

- `build-system`: `cmake-build-system`, Release build, tests run in the `check` phase.
- `source`: the local checkout (`local-file` with `git-predicate`), so `guix build -f guix.scm` builds the working tree.
- `native-inputs`: `pkg-config`, the test framework.
- `inputs`: SDL2, Mesa (OpenGL), ALSA, JACK, RtAudio, RtMidi, and from Phase 8 the LV2 headers, and ImGui / nlohmann-json if Guix packages them.
- `license`: the synth's own license (**GPL-3.0-or-later**, see below), plus each vendored library's license.

**Rules:**

- Prefer Guix's packages over vendored copies. Vendor only what Guix lacks (likely `imgui-knobs` and ImPlot), with a CMake option to use system copies when they exist.
- No network access during the build: every dependency is a Guix input or in `third_party/`.
- `make install` puts the binary in `bin/`, presets in `share/synth/presets`, and the desktop entry and icon in `share/applications` and `share/icons`.
- The app finds its presets relative to its install prefix, and stores user presets in `~/.local/share/synth/presets`.
- Render tests run inside the build (no sound card needed); tests that need audio hardware are skipped there.

**License:** the synth is **GPL-3.0-or-later**. Every dependency (Dear ImGui, ImPlot, imgui-knobs, nlohmann/json, RtAudio, RtMidi, SDL2, DPF, the VST3 SDK under MIT) is permissive and compatible with it. Each source file carries an SPDX header.

**Commands:**

```
guix shell -D -f guix.scm     # development environment
guix build -f guix.scm        # build and test the package
guix package -f guix.scm      # install it into your profile
```

**Later, optional:** publish a small personal channel (a git repository with `.guix-channel` and the package module), so both machines get it with `guix pull` and `guix install synth`. Submitting to Guix itself would mean unbundling every vendored library first.

---

## 7. Testing

- **Unit tests** (Catch2 or doctest) for each module, using the ranges and defaults in section 4: a known input gives the expected output (e.g. low-pass at 1 kHz attenuates 10 kHz by the expected amount; envelope reaches sustain at the right time).
- **Render tests:** an offline command renders a short note to a WAV file for listening and comparison, with no sound card needed.
- **Real-time safety checks:** run under a debug build that traps allocation on the audio thread (a custom `operator new` hook), plus AddressSanitizer and ThreadSanitizer builds in CI.
- **Performance test:** time one block for each module, for a full voice, and for 1, 2, 4 and 8 voices serial and parallel; log the CPU budget used, on both the desktop and the laptop.
- **Note logic tests:** merging keyboard and sequencer notes, arp over held notes, last-note priority, Retrigger vs Legato, sustain pedal, all-notes-off.
- **Gain staging:** a full-scale saw with every filter on, maximum resonance and all effects at full mix never exceeds 0 dBFS after the limiter.
- **Parallel correctness:** render the same MIDI serially and in parallel and compare the outputs; ThreadSanitizer build covers the worker pool.
- **Listening checks** at the end of each phase, done by you on real hardware.

## 8. Risks

| Risk | Mitigation |
|---|---|
| Audio dropouts from allocation or locks in the callback | Preallocate everything; lock-free queues; the allocation trap in debug builds |
| Threading bugs between GUI, MIDI and audio | One owner per piece of state; ThreadSanitizer builds |
| Aliasing on saw/square | PolyBLEP oscillators |
| Reverb or other effects too heavy with 2 × 10 effects | Profile per module; share delay/reverb after the final mixer if needed |
| Missing Guix packages | Check early in Phase 1; vendor what Guix lacks; package anything else that's missing |
| Waking worker threads adds jitter, causing dropouts at small buffers | Serial fallback below a threshold; spin-then-yield waits; real-time priority for workers; measure at 64–256 samples |
| Laptop power saving or thermal throttling | Test on battery; recommend 256-sample buffers on the laptop; per-core load display shows headroom |
| Plugin GUI misbehaves in some hosts (resizing, focus, high-DPI) | Keep the panel's code free of SDL so DPF can host it; test in several DAWs |
| Package build breaks while the app still runs in `guix shell` | Build the package at the end of every phase, not just at the end |
