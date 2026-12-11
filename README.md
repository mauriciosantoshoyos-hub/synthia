# Synth

A 1–8 voice software synthesizer (Phase 8). Engine library, unit tests, and an offline renderer. The ImGui panel is built when SDL2 and OpenGL are available. Plugin formats (VST3/CLAP/LV2) need DPF (`-DSYNTH_WITH_DPF=ON` and `DPF_DIR`).

## Build

Do not copy a `build/` directory from another machine. `./build/synth` must be a CMake-built ELF, not a shell wrapper.

```
rm -rf build
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/synth
```

Needs C++20, CMake ≥ 3.16, SDL2, and OpenGL. On Debian/Ubuntu: `libsdl2-dev libgl-dev`. On Arch: `sdl2 mesa`.

With Guix, from the repo root:

```
./guix_run.scm
```

That uses `guix shell -D -f guix.scm make` to compile into `./output` when `./output/bin/synth` is missing, then runs it. Later launches skip the build. Force a rebuild with `./guix_run.scm --rebuild`. Extra args after `--` go to synth.

Equivalent by hand:

```
guix shell -D -f guix.scm make -- cmake -S . -B .build-guix -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$PWD/output
guix shell -D -f guix.scm make -- cmake --build .build-guix
guix shell -D -f guix.scm make -- cmake --install .build-guix
./output/bin/synth
```

`guix build -f guix.scm` then `guix package -f guix.scm` installs `synth` on PATH.

## Hear a note (no sound card)

```
./build/synth-render --note 60 --ms 800 --wave saw --out note.wav
```

Waves: `sine`, `saw`, `square`. Saw and square use PolyBLEP.

## GUI

`./build/synth` when CMake finds SDL2 and OpenGL. Keyboard: Z X C V B N M = C4–B4, `,`/`.` octave, Space play/stop, Q panic. Top bar: **A− / A+ / Reset** change UI font by 1 point (8–32, default 16; Ctrl+−, Ctrl+=, Ctrl+0). **Dark / Light** switch immediately. Font size and theme persist in `$XDG_CONFIG_HOME/synth/ui.json` (or `~/.config/synth/ui.json`). Double-click a knob to reset. Needs an X11 display.

## What works

- Oscillator: sine, PolyBLEP saw/square, octave, fine cents
- Noise: white / pink / brown
- Mixer: osc and noise levels
- Parallel TPT SVF low-pass, high-pass, band-pass (sum / N; dry if all off)
- LFO 1 → pitch (cents), LFO 2 → filter cutoff (octaves) and amp volume
- Parameter smoothing on pitch, cutoff, and amp gain
- ADSR envelope into amp, velocity sensitivity, velocity-to-cutoff
- MIDI note on/off, last-note-wins, sustain, pitch bend, mod wheel, panic (CC 123/120)
- 1–8 voices, MIDI channel or round-robin routing, final mixer with pan/level/master limiter
- Ten per-voice stereo effects (distortion, bitcrusher, compressor, EQ, chorus, flanger, phaser, tremolo, delay, reverb)
- Parallel voice rendering for 3+ voices (serial fallback for 1–2)
- Shared clock, per-voice arpeggiator, 32-step sequencer, legato and glide
- JSON presets (`nlohmann/json`) with 40 factory patches; previous/next, save, init
- Light/Dark UI themes and A−/A+ font size (persisted per user)
- Host parameter map for plugins (stable `v{n}.{module}.{param}` IDs, JSON state)
- Offline stereo WAV render; output scope and spectrum

## Plugins

Host parameters live in `src/plugin/plugin_params.cpp` (all 8 voices always, automatable knobs only). Full VST3, CLAP and LV2 binaries need DISTRHO Plugin Framework:

```
cmake -S . -B build -DSYNTH_WITH_DPF=ON -DDPF_DIR=/path/to/dpf
```

This environment has no DPF tree, so plugin bundles are not built here. The parameter map and JSON state round-trip are covered by unit tests.

## License

GPL-3.0-or-later. Vendored Dear ImGui, ImPlot, imgui-knobs, nlohmann/json, and doctest are MIT; see `third_party/`.
