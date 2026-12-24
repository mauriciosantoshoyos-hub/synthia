# Synthia

A software synthesizer with one to eight voices for Linux. Each voice has its own sound, effects, arpeggiator and sequencer. What it does and why is in [spec.md](spec.md).

![The panel](docs/panel.png)

## Run it with Guix

```
./guix_run.scm
```

This builds into `./output` the first time, and again whenever the source has changed. `./guix_run.scm --rebuild` starts from nothing. Arguments after `--` go to the program.

To install it: `guix package -f guix.scm`.

## Build it with CMake

Needs a C++20 compiler, CMake 3.16, SDL2, OpenGL and ALSA (Debian: `libsdl2-dev libgl-dev libasound2-dev`).

```
cmake -S . -B build
cmake --build build -j
./build/synth
```

## Play

- **MIDI keyboard:** plug it in; it works at once. To play from another program, choose it in *Settings*. *Settings* has the choice of device, and whether notes go to voices by channel, to the next free voice (for chords) or to all voices at once.
- **Presets:** every voice has its own. Pick a voice's tab, then its preset; the other voices stay as they are. **Setups…** loads or saves all voices together, and has complete grooves to start from.
- **Computer keyboard:** `Z` to `M` and `Q` to `U` are two octaves of piano keys, with the black keys in the row above. `,` and `.` change the octave. `Space` starts and stops the sequencers. `Esc` silences everything.
- **Knobs:** drag, with `Shift` for fine steps. Double-click resets. Right-click types a value. "5" means the unit on display; "5 ms", "2.4k" and "-inf" work too.
- **Size:** `Ctrl` with `+`, `-` and `0`, or the A− and A+ buttons.

Your presets are in `~/.local/share/synth/presets` (setups in `setups` below it), and settings in `~/.config/synth/ui.json`.

## Test

```
ctest --test-dir build --output-on-failure
```

Add `-DSYNTH_SANITIZE=thread` or `-DSYNTH_SANITIZE=address,undefined` to the first CMake command for a checked build, and `-DSYNTH_WERROR=ON` to fail on warnings.

## Without a sound card

```
./build/synth-render --preset "Acid Sequence" --no-note --ms 4000 --out acid.wav
```

## Plugins (VST3, CLAP, LV2)

These need a copy of [DPF](https://github.com/DISTRHO/DPF), and don't have the panel yet: the host shows its own controls.

```
cmake -S . -B build -DSYNTH_WITH_DPF=ON -DDPF_DIR=/path/to/DPF
cmake --build build --target synthia-lv2 synthia-clap synthia-vst3
```

They end up in `build/bin`.

## License

GPL-3.0-or-later. Vendored libraries and the Inter font keep their own licenses; see [third_party](third_party/README.md).
