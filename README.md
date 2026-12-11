# Synth

A 1-voice software synthesizer (Phase 1). Engine library, unit tests, and an offline renderer. The ImGui panel is built when SDL2 and OpenGL are available.

## Build

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

With Guix (when installed):

```
guix shell -D -f guix.scm
guix build -f guix.scm
```

## Hear a note (no sound card)

```
./build/synth-render --note 60 --ms 800 --wave saw --out note.wav
```

Waves: `sine`, `saw`, `square`. Saw and square use PolyBLEP.

## GUI

`./build/synth` when CMake finds SDL2 and OpenGL. Keyboard: Z X C V B N M = C4–B4, Q = panic. This environment has no SDL2/GL headers, so the GUI target is not built here.

## What works

- Oscillator: sine, PolyBLEP saw/square, octave, fine cents
- ADSR envelope (convex attack, exponential decay/release) into amp
- Amp gain (dB) and velocity sensitivity
- MIDI note on/off and panic (CC 123/120) on channel 1
- Offline stereo WAV render
- Scope tap from the audio thread (ring buffer)

## License

GPL-3.0-or-later. Vendored Dear ImGui, ImPlot, imgui-knobs, and doctest are MIT; see `third_party/`.
