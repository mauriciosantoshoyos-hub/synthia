# Synthia

[![Buy Me a Coffee](https://img.shields.io/badge/Buy_Me_a_Coffee-support-FFDD00?logo=buymeacoffee&logoColor=black)](https://buymeacoffee.com/mauriciosarr)

A software synthesizer with one to 16 tracks, for Linux, Windows and macOS. Each track has its own sound, effects, arpeggiator, sequencer and loop, and plays one to eight notes at once. What it does and why is in [spec.md](spec.md).

**New here?** Read [the manual](docs/synthia-manual.pdf): every section in pictures, then a song from the first kick drum to Spotify. The song it makes is [first-light.mp3](docs/first-light.mp3).

![The panel](docs/panel.png)

## Run it with Guix

```
./start_guix.scm
```

This gets the newest version, and builds it into `./output` when something has changed. `--no-update` leaves the source as it is, and `--rebuild` starts from nothing. Arguments after `--` go to the program.

To install it: `guix package -f guix.scm`.

## Run it on Windows

1. Put `start_win.bat` into a folder of its own. It is at the top of this repository.
2. Double-click it. The first time, it gets everything it needs and builds Synthia, which takes some minutes.
3. Start Synthia with the same file from then on. It looks for a newer version first, and builds only what has changed.

It needs Windows 10 or 11 (64-bit) and about 2 GB of disk space, and installs nothing. The compiler (280 MB), SDL2, and Git if you don't have it are downloaded once, into a folder `.win` beside the file.

**The finished program** is the folder `Synthia-Windows`. It is complete: copy it to another computer or a USB stick and start `Synthia.exe`. Your settings, presets and maps are in its folder `portable`, and an update never touches them. Without that folder they go to `%APPDATA%\Synthia`.

`start_win.bat --no-start` only updates and builds, and `--rebuild` starts from nothing. Other arguments go to the program.

## Run it on macOS

Open Terminal and paste these two lines:

```
git clone https://github.com/mauriciosantoshoyos-hub/synthia.git
synthia/start_macos.command
```

The first time takes some minutes. If your Mac has no compiler yet, it offers to install Apple's. From then on, double-click `start_macos.command` in the folder `synthia`. It looks for a newer version first, and builds only what has changed.

It needs macOS 11 or newer. CMake (90 MB) and SDL2 are downloaded once, into a folder `.mac` beside the file.

**The finished program** is `Synthia.app` in the same folder. It is complete: drag it into *Applications*, or copy it to another Mac of the same kind (Intel or Apple). A Mac that gets it over the internet asks before it starts it for the first time; allow that under *System Settings → Privacy & Security*. macOS asks for the microphone when you add a mic track, and again after an update.

`--no-start` and `--rebuild` work as on Windows.

## Build it with CMake

Needs a C++20 compiler, CMake 3.16, SDL2, OpenGL and ALSA (Debian: `libsdl2-dev libgl-dev libasound2-dev`).

```
cmake -S . -B build
cmake --build build -j
./build/synth
```

## Play

- **Signs:** rest the mouse on a button to read what it does.
- **MIDI keyboard:** plug it in; it works at once. To play from another program, choose it in *Settings* (the gear). It plays the selected track. *Settings* can also send notes to tracks by channel, to the next free track or to all tracks at once.
- **Help:** press the question mark or `F1`, then click anything to read what it does. It also has a diagram of the whole synth.
- **Tracks:** each one has a preset, mute, solo and a loop. *Add a track* makes another one, × takes one away, and neither changes the others. Click a track's number to see its sound below and to play it. With many tracks, *Fold the others* makes room. The row above its controls is for a color, a name and a note of your own.
- **Chords:** the *notes* menu on a track says how many notes it plays at once. Parts that then exist once per note are marked “×5”.
- **Loops:** press *Rec* on a track and play. What you played comes back on every round, and you can add more on top. The metronome in the top bar helps to keep time.
- **Song:** each track keeps eight loops, A to H, of 1 to 64 bars. On the *Song* timeline, click a lane to put a loop there, drag blocks to move or stretch them, and right-click for more. The buttons above it play, pause, stop and wind. Drag the marker to go somewhere, or click its head and use the arrow keys. *Record the song* makes a WAV file of it, from start to end.
- **Fades and sweeps:** drag the two dots on a block to fade it in or out. Right-click it for its level, a filter and a pan that change while it plays.
- **Faders that move by themselves:** press *Faders* in the Song section and click on a lane to set keyframes, for a track or for the full mix. Or press *Record fader moves*, play the song, and move the faders of the mixer or of your controller. The diamond on a mixer strip sets a keyframe at the marker.
- **Visualizer:** at the bottom of the page. It shows the full mix and every track as waveforms, and which frequencies they cover, in the colors of the tracks. The grey band is what finished songs usually have, and stripes mark a gap. Click a range, such as *Mids*, to read what one hears there and how to fill or tame it. The box in front of a track mutes it: you neither hear nor see it, and its M follows. It also works for recordings that you play.
- **Your voice:** *Add a mic track*, choose how many bars, press *Rec* and sing. Four clicks count you in, and it stops by itself. Wear headphones. *Hear me* lets you hear yourself with the effects. Once for your equipment, click the *Mic* meter and then *Measure*, so that recordings are exactly in time.
- **Play** at the top (or `Space`) is for everything: the song, or all loops and sequencers that are switched on. The sequencer's own Play is for that track only.
- **Arpeggiator:** plays the notes of a chord one by one. It takes them from the keys, the loop and the sequencer. To arpeggiate a sequence, switch both on, pick a chord next to *Hold*, and give the sequencer a slower rate than the arpeggiator, such as 1/4 and 1/16.
- **Sequencer:** click steps on, drag them up or down for the note or sideways to another step (`Ctrl` copies; `Cmd` on a Mac), or press *Rec* on its card and play. While it runs, each note goes to the nearest step. With several notes on the track, each step has a row for each note. While it is stopped, each key or chord fills one step and moves on to the next, and *Rest* leaves one silent.
- **Presets:** choosing one changes only that track, and only its sound: your pattern and the number of notes stay. **Setups…** loads or saves all tracks together, and has complete grooves to start from.
- **Computer keyboard:** `Z` to `M` and `Q` to `U` are two octaves of piano keys, with the black keys in the row above. `,` and `.` change the octave. `Esc` silences everything.
- **Knobs:** drag, with `Shift` for fine steps. Double-click resets. Right-click types a value. "5" means the unit on display; "5 ms", "2.4k" and "-inf" work too.
- **Mixer:** along the bottom, a fader, pan, mute and solo per track.
- **Record the full mix:** *Record* beside the faders saves everything you hear as a WAV file, and *Play* plays it back.
- **Record one track:** the button next to a track's *Rec* says what Rec records into: its loop, a MIDI file, a WAV file, or several of them. To use the notes again with another sound, load the MIDI file into any track's loop from the same menu.
- **Edit recorded sound:** press *Edit* next to a waveform, or double-click it. Drag to choose a part, then cut it out, silence it, copy it, fade it, turn it around or make it louder. The original is always kept, and *Undo* goes all the way back. A take plays with your edits at once; an edited mix is saved as a new file.
- **New Project** (top bar) starts again with one empty track, and **Close** in the corner ends Synthia. Both ask first if there is something that you haven't saved.
- **Save Project** (top bar) puts everything into one folder: `project.json`, which brings it all back, and MIDI and WAV files of each track and of the mix for other programs. **Import Project** opens it again, and can undo that. The WAV files are worked out while you go on playing.
- **Export Track** (on each track) does the same for one track, and **Import Track** adds it to any project.
- **Quality and folder:** set for the mix under *Files and quality…*, and for each track under the button next to *Rec*. Files go to `Synthia` in your music folder unless you choose another folder.
- **Size:** `Ctrl` (`Cmd` on a Mac) with `+`, `-` and `0`, or the A− and A+ buttons.

### Controllers

An **Akai APC mini mk2** works as soon as it is plugged in, lights included. If Lampboard uses the same controller, stop it first: both would act on every button and set every light.

| Control | What it does |
|---|---|
| Faders 1–8, last fader | Level of eight tracks, master level |
| Buttons under the pads | Mute |
| *Shift* | With more than eight tracks: switch between tracks 1–8 and 9–16 |
| Pads, row 1 from the top | Select a track (white for 1–8, light blue for 9–16) |
| Pads, row 2 | Record (red) |
| Pads, row 3 | Loop on or off (green) |
| Pads, row 4 | Solo (blue) |
| Pads, rows 5–8 | The 32 sequencer steps of the selected track (orange; white where it plays) |
| Buttons on the right, from the top | Play, click, record, clear the loop, previous preset, next preset, add a track, panic |

A fader does nothing until it reaches the value on the screen, so the sound never jumps.

**To change it, or to use another controller:** press *Map controls*, click anything outlined on the panel, and then use the button, pad, knob or fader that should do it. *Done* or `Esc` ends it. Each controller's map is a text file in `~/.local/share/synth/maps` (on Windows `portable\maps`, on macOS `~/Library/Application Support/Synthia/maps`); [maps](maps) has the ones that come with Synthia, and [spec.md](spec.md#controller-maps) explains the format.

Your presets are in `~/.local/share/synth/presets` (setups in `setups` below it), and settings in `~/.config/synth/ui.json`. On Windows, all of them are in `Synthia-Windows\portable`, and on macOS in `~/Library/Application Support/Synthia`.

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

## Publish a release

[docs/releasing.md](docs/releasing.md) explains step by step how to put finished downloads for Windows, macOS and Linux on GitHub.

## License

GPL-3.0-or-later. Vendored libraries and the Inter font keep their own licenses; see [third_party](third_party/README.md).
