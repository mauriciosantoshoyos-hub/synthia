# Synthia spec

A multitimbral software synthesizer with 1–8 voices (one to start with), written in C++ for Linux (Guix, X11).
Each voice is a self-contained mono synth with its own settings, note sources and effects.
The design reference is the "Synth UI" canvas and the "Simple synth routing" whiteboard.

---

## 0. Glossary

The same words are used in this spec, the code and the panel.

| Term | Meaning |
|---|---|
| **Voice** | One complete mono synth with its own settings, note sources and effects. There are up to eight. Plays one note at a time. |
| **Module** | One mono stage of a voice's sound path or a modulator, such as the oscillator or an LFO. |
| **Effect** | One of the ten stereo stages after the amp. |
| **Parameter** | One setting, with an id, range, default, unit and curve. `ParamInfo` in the code. |
| **Held notes** | The notes a voice is holding, whatever holds them: a key, the pedal, the arpeggiator's Hold, or the sequencer. |
| **Step** | One position in the sequencer's pattern, or one tick of the arpeggiator. |
| **Gate** | How long a step's note lasts, as a share of the step. 100% ties it to the next step. |
| **Swing** | How late every second step comes, as a share of a step. 33% is a triplet feel. |
| **Transport** | The shared play/stop state. Loops, sequencers and the click follow it. |
| **Track** | A voice's row in the Voices section. |
| **Loop** | Notes that a voice recorded and repeats. `Looper` in the code. |
| **Click** | The metronome. |
| **Recording** | A file with the sound of the full mix or of one voice (WAV), or the notes of one voice (MIDI). |
| **Full mix** | Everything that leaves the final mixer: all voices with their levels, and the limiter. |
| **Controller** | A MIDI device with buttons, pads, knobs or faders. |
| **Control** | One button, pad, knob or fader of a controller. |
| **Target** | Something in Synthia that a control can work, with an id such as `voice1.mixer.level`. |
| **Assignment** | One control paired with one target. |
| **Map** | A file with a controller's controls, lights and assignments. |
| **Mapping mode** | Clicks on the panel choose targets, and the next control that is used gets the target. |
| **Trigger mode** | Retrigger restarts the envelope on every note. Legato slides between overlapping notes. |
| **Tail** | What an echo or reverb still plays after its input went quiet. |
| **Block** | The stretch of audio rendered in one go, 64 to 1024 samples. |
| **Panel** | The program's window. |
| **em** | The height of the panel's text. All sizes in the panel are multiples of it. |
| **Preset** | The sound of one voice: its modules, effects, arpeggiator and sequencer pattern. |
| **Setup** | All eight voices together with their loops, the voice count, routing, tempo and final mixer. |
| **Category** | The kind of sound a preset is: Bass, Leads, Keys, Plucks, Pads, Sequences, Drums, Effects or Other. |
| **Factory preset** | A read-only preset or setup that comes with the program. The user's own are **user presets**. |

---

## 1. Goals

- Play from a MIDI keyboard with low enough latency to feel responsive (target ≤ 10 ms buffer).
- 1–8 independent voices (one to start with), each a track with its own sound and loop.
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
| Build | CMake + GCC or Clang | Release builds with `-O2`. |
| Audio I/O | SDL2 | Callback-based output stream. SDL picks PipeWire, PulseAudio, JACK or ALSA. |
| MIDI | ALSA sequencer (`alsa-lib`) | Read on its own thread. Devices can be shared with other programs, and plugged in at any time. |
| Plugins | DPF (DISTRHO Plugin Framework, ISC) | Phase 8. Builds VST3, CLAP and LV2 from one plugin class. |
| GUI | Dear ImGui on SDL2 + OpenGL 3 (standalone); on DPF's OpenGL window (plugins) | Immediate-mode, redraws every frame. Knobs, graphs and the scope are our own, in `gui/widgets`. |
| Font | Inter, built into the program | The same text on every system. |
| Presets | JSON with `nlohmann/json` | One file per preset, holding every voice. |
| Tests | doctest | |
| Packaging and dev environment | Guix: `guix.scm` package definition | `guix shell -D -f guix.scm` gives the development environment; `guix build -f guix.scm` builds and tests the package. Use Guix's own packages for SDL2, Mesa, ALSA and X11; the small libraries are vendored in `third_party/`. See section 6a. |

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

- **The engine is a library.** `synth_core` holds all DSP, voices, note sources and presets, and knows nothing about SDL, ALSA or DPF. It takes MIDI events and a block size, and returns audio. The standalone app and the plugins are thin front ends around it, so no phase paints itself into a corner.
- **The GUI talks to the engine only through parameters and messages.** Every parameter is one lock-free shared value that any thread may read or write. Notes and Panic are messages in a queue. The GUI never touches playing state, so the same panel code can run in the standalone app and inside a DAW.
- **A parameter's table is its only definition.** Range, default, steps and choice names live in `ParamInfo`, and the panel, presets and plugin parameters all come from it.
- **Parameter IDs are stable** once released, because DAWs save automation and projects by ID.
- **Threads:** audio (SDL callback, or the host's audio thread in a plugin), a pool of voice workers, MIDI, GUI (main thread). Only the audio thread and the voice workers touch DSP state. Controllers are handled on the MIDI thread, which sets parameters directly; what needs the panel (presets, adding a voice) waits for the GUI thread, and so do the lights. Those two share a lock that the audio thread never takes.
- **Voice count is a setting (1–8).** Voices live in a fixed array of 8, preallocated at startup; changing the count only turns voices on or off, never allocates. Inactive and silent voices cost nothing.
- **Parallel voice rendering.** Voices share nothing until the final mixer, so each block they render in parallel:
  - A pool of worker threads (up to cores − 1, at most 7) is created at startup, never during playback, and runs at real-time priority where the system allows (`SCHED_FIFO` for the `audio` group). Between blocks they sleep on an atomic, so an idle synth uses no CPU.
  - Each block, the audio thread publishes the block's work, workers claim voices with an atomic counter, render into their voice's own buffer, and the audio thread renders voices too, then waits on an atomic counter (spin briefly, then sleep, so that a real-time audio thread can't keep the workers off the processor). No mutexes, condition variables or allocation in this path. The job number, item count and next item share one atomic word, so a worker that wakes up late can't take work from a job it doesn't know.
  - The final mixer sums the voice buffers on the audio thread after all voices finish.
  - Below a threshold (e.g. 2 active voices or small blocks), render on the audio thread alone, since waking workers costs more than it saves.
  - In a plugin, the DAW already runs tracks on other cores, so there the synth starts no threads of its own.
  - Each voice's output is identical whether rendered serially or in parallel (tested).
- **Recording never disturbs the sound.** The audio thread only puts samples and notes into lock-free queues that hold five seconds, and takes playback from another. One file thread does everything else. A recording starts and ends on a block, and several can run at once. The WAV header is brought up to date twice a second, so after a crash the file still plays. A plugin has no recorder.
- **Block processing, exact timing.** The audio callback asks for one block. Inside it, notes, sequencer steps and arpeggiator steps start on their exact sample. Live MIDI is played one block late, which keeps the time between notes exact.
- **A silent voice sleeps.** It renders nothing until the next note, once its envelope and tails have ended. When it wakes, it takes over any settings that changed meanwhile at once.
- **Nothing clicks when a setting changes.** Continuous values glide over about 5 ms, choices (wave, distortion mode, phaser stages) crossfade, and reverb sizes glide like tape. Tests change them in mid-note and measure the largest step.
- **A fault stays small.** If a voice ever produces an invalid number, that block is silent and the voice starts afresh.
- **Mono, then stereo.** Oscillator → noise → mixer → filters → amp run in **mono**. At the start of the effects chain the signal is copied to two channels, and every effect is stereo in, stereo out. Each voice therefore outputs **stereo**, and the final mixer pans and sums stereo voices.
- **No allocation, locks or system calls in the audio callback.** Preallocate every buffer (delay lines, reverb) at startup for the largest buffer size and sample rate. The GUI and MIDI threads each send notes through their own single-producer, single-consumer lock-free ring buffer that the callback drains at the start of each block.
- **Visual data flows back** the same way: the audio thread writes scope samples and levels into a lock-free ring buffer; the GUI reads it each frame.
- **All playing state lives in the Voice.** No globals. Oscillator phase, filter memory, envelope stage and effect buffers belong to the voice instance.
- **Parameters are smoothed** (one-pole, about 5 ms) to avoid clicks when knobs move. Switches fade in and out the same way.
- **One `Module` interface.** Each module implements `process(AudioBlock& io, const Context&)`, `reset()` and `prepare(sampleRate, maxBlock)`. `AudioBlock` holds 1 or 2 channel pointers and a frame count: sound-path modules take mono blocks, effects take stereo blocks. Each module exposes a table of `ParamInfo` (id, name, min, max, default, unit, curve, automatable), so the GUI, presets and plugin parameters are generated from it.

---

## 4. Module reference

Ranges and defaults are decisions for v1; change them here if they don't sound right. **Where the design files (whiteboard, UI mockup) differ from this spec, this spec wins.**

**Knob curves:** frequencies and times use logarithmic knobs; levels in % are linear; gains are in dB. Every parameter has an `automatable` flag (see Phase 8).

### Note input

| Module | Parameters |
|---|---|
| MIDI input (shared) | Device: one, or all connected hardware (default). Ports of other programs are only heard when chosen, because some send notes that aren't meant as music, such as Lampboard's, which light a controller's buttons. Routing: the selected voice (default), by MIDI channel (channel N → voice N, and channels without a voice are ignored), round robin, or layered (every voice plays every note, so that sounds stack up). With the selected voice, a key that goes up always ends its note, even after another voice was selected. When a device disappears, its keys and pedal are let go; the other devices play on undisturbed. A change of routing lets go of all keys, because their note-offs would go elsewhere. |
| Voice manager | Voice count 1–8 (the program starts with 1, the plugins with 2). Round robin prefers a silent voice, then one that is only releasing, then one that only the pedal holds, then takes the oldest note. Pitch bend, mod wheel and pedal then act on all voices. Voices that are switched off keep following the controllers, so they are in tune when they come back. |
| Sequencer (per voice) | On/off; 32 steps; per step: on, note (0–127), velocity (1–127), gate (10–100% of a step); length 1–32 steps; rate 1/4, 1/8, 1/16, 1/32 (+ triplets); direction: forward, reverse, ping-pong, random; swing 0–75%; patterns saved per voice, and can be copied between voices |
| Recording steps (per voice) | While the sequencer runs, a key fills the nearest step with its note and velocity, and how long it was held becomes the gate, one step at most. A key that comes a little early isn't heard a second time when its step arrives. In random order, the step that plays now is filled. While the sequencer stands still, each key fills the step at the cursor, keeps its gate, and moves the cursor on; after the last step comes the first. A rest makes the step silent and moves on. All keys go to the voice that records, whatever the routing. Selecting another voice ends the recording. |
| Loop (per voice) | On/off, record; length 1, 2, 4 or 8 bars; notes move to the nearest 1/8, 1/16 (default) or 1/32, or stay as played. Holds 256 notes. Recording adds to what is there, round after round. A note joins the loop when its key goes up, and is first repeated on the next round. Recording takes the notes of keys, not those of the sequencer or the loop itself. It selects the voice, switches its loop on and starts the transport. Stopping the transport stops recording. The loop plays through the arpeggiator, like keys do. |
| Click (shared) | On/off; a click on every beat while the transport runs, higher on the first of a bar. It isn't part of a setup. |
| Arpeggiator (per voice) | On/off; pattern: up, down, up-down, random, as played; rate 1/4–1/32 (+ triplets); octaves 1–4; gate 10–100%; swing 0–75%; hold (latch); chord: none, fifth, major, minor, 7th, minor 7th, sus 4, built on every note it gets. It plays what the keys, the loop and the sequencer hold. A sequencer step then lasts until the next one, whatever its gate, and starts the arpeggio anew if there is room for more than one of its notes |
| Clock (shared) | Tempo 40–240 BPM (standalone: internal, with play/stop; plugin: follows the host's tempo and transport). Sequencers and arps of all voices use it. Starting the transport goes back to step 1. The step a sequencer plays depends only on the place in the song, so sequencers that start at different times agree, and a plugin plays the right step wherever the host starts. Arpeggiators keep running on the beat while the transport is stopped, and a new chord starts from its first note. |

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
| All notes off (CC123), All sound off (CC120) | Fade the voice out within 5 ms and clear its tails. With routing by channel, only the voice on that channel. The Panic button does this for all voices and stops the transport. |
| Reset all controllers (CC121) | Centers pitch bend, lifts the pedal, and gives LFO 1 its full depth back |
| Aftertouch, other CCs | Ignored in v1 |

### Sound path (per voice, mono)

The voice is **mono from the oscillator to the amp**, and **stereo from the start of the effects chain** (section 3).

| Module | Parameters |
|---|---|
| Oscillator | Wave: sine, saw, square (PolyBLEP saw and square); pitch from note, 20 Hz–20 kHz; octave −2…+2; fine ±100 cents |
| Noise | On/off; color: white, pink, brown. (Its level is set in the mixer.) |
| Mixer | Oscillator level 0–100% (default 80%); noise level 0–100% (default 0%) |
| Filters | Low-pass, high-pass and band-pass from one state-variable filter (TPT/Cytomic SVF) per voice section, each with on/off, cutoff 20 Hz–20 kHz and resonance 0–100% (Q 0.5–20). Active filters run in parallel; their outputs are summed and scaled by 1/N, where N is the number of active filters. **All three off:** the mixer signal passes straight through to the amp. |
| Amp | Gain −24 to +12 dB (default 0). It also sets how hard the effects are driven. Envelope, velocity and LFO 2 act here. |
| Voice output | Level −24 to +18 dB (default 0), after the effects. It is saved with the preset and makes presets equally loud without changing how they sound; the balance between voices is in the final mixer. All factory presets are matched. |
| Envelope (ADSR → amp) | Attack 1 ms–5 s, decay 1 ms–5 s, sustain 0–100%, release 1 ms–10 s. Attack rises on a slightly convex curve and is over exactly when its time is up; decay and release are exponential (analog-style) and 95% done in their time. |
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
| 8 | Tremolo | Shape sine/square; rate 1–20 Hz (or tempo-synced 1/32–1/1 with dotted and triplet; it then pulses on the beat); depth 0–100% | Same on both channels |
| 9 | Delay | Time: free 1 ms–2 s, or synced 1/32–1/1 with dotted and triplet; feedback 0–95%; tone 500 Hz–20 kHz (one-pole low-pass in the feedback path); ping-pong on/off; mix 0–100% | Ping-pong alternates L/R |
| 10 | Reverb | Type room/hall/plate (presets for size and diffusion); size 0–100%; decay 0.1–20 s; damping 0–100%; pre-delay 0–200 ms; mix 0–100%. Freeverb-style to start. | Stereo (decorrelated L/R) |

Bypassed effects cost no CPU. Delay and reverb tails keep ringing after the note ends and after the effect is switched off (the tail finishes, then the effect stops processing).

### Output

| Module | Parameters |
|---|---|
| Voice output (display only) | Scope, spectrum and level meter of the selected voice, before the final mixer; no controls |
| Final mixer | For each active voice: level −inf to +6 dB (default 0; −60 dB and below is silence) and pan L–R (equal power, −3 dB in the middle); mute and solo (while any voice in use is soloed, only soloed voices are heard; mute wins over solo); master level −inf to +6 dB; a limiter on the master output that never lets the peak past 0.98 and leaves everything below it untouched (with a "limiting" light) |
| Recorder: full mix | Record and play back. Always a WAV file: everything is baked in, the click is left out. Play, stop, back to the start, and a click on the picture to go somewhere. Playing a recording stops the transport, and starting to record stops playback. A recording made at another sample rate is converted. |
| Recorder: each voice | A track's Rec records into any of: its loop (default), a MIDI file, a WAV file. The WAV is the voice's finished sound before the mixer, so level, pan, mute and solo don't matter. The MIDI file holds the notes that were heard, including those of the sequencer, the loop and the arpeggiator, with pitch bend, mod wheel and tempo. Without the loop, Rec leaves the transport alone. A MIDI file can be loaded into any track's loop (up to 8 bars and 256 notes), which plays it with that track's sound. |
| Recording format | For the mix and for each voice on its own: 16-bit, 24-bit (default) or 32-bit float, and a folder (default `$XDG_MUSIC_DIR/Synthia` or `~/Music/Synthia`). The sample rate is the engine's. Names start with the time, such as `2026-12-24T081500-voice-2-Pluck.wav`; no file is ever written over. |
| Audio engine | Sample rate 44.1 or 48 kHz; buffer 64–1024 samples; shows latency (buffer ÷ rate); parallel rendering on or off; shows the share of the available time that rendering takes |
| Presets | Each voice has its own preset, shown on its track. Loading one changes only the selected voice: never another voice, the voice count, the mixer or the tempo. Any voice can be removed, and the ones after it move up. That changes no sound, and the voice comes back as it was when a voice is added again. Loops, mute and solo belong to the setup, not to the preset. The preset list shows categories on the left and their presets on the right, stays open while sounds are tried, and has a "Your own" group. Also previous/next, Save, Save as (with a name and a category), Rename, change of category, Delete, and Init. Anything a file leaves out gets its default, so no preset depends on the one before. Factory presets are read-only; saving under the same name makes a user preset that takes its place until it is deleted. Save lights up while the voice has unsaved changes. Loading another preset keeps them, and More… brings them back. **A preset changes the sound, not what the voice plays:** a pattern or arpeggio that the user made stays, and so does any pattern when the new preset has none. Only otherwise does the preset bring its own; More… can load it at any time. "Start from scratch" and setups replace both. |
| Play chords | In More…: gives all eight voices the selected voice's sound and shares the notes of a keyboard among them, because a voice plays one note at a time. |
| Setups | A menu of their own, because they replace all voices, the mixer and the tempo. Load, Save, Rename, Delete, and starting over with one empty voice. The voices from before can be brought back. Files from older versions with more than one voice are setups; those with one voice are presets. |

### Panel

- **Everything scales with the text.** All sizes are in em. The text size (8–32 points, A− and A+, Ctrl with +, − and 0) is multiplied by the display's scale: `$SYNTH_SCALE`, or else the desktop's `Xft.dpi`.
- **It fits any window.** From about 85 em wide the sound section is a diagram with arrows. In a narrower window the cards wrap in signal order. Cards never overlap, and only the page scrolls; the top and bottom bars stay.
- **It is easy to read.** Dark and Light are explicit choices. In both, body text has a contrast of at least 7:1, small text and titles 4.5:1, and curves 3:1 (tested).
- **Every parameter has a control,** with its value and unit in words. Choices are buttons with names, never knobs. An effect or module that is off is dimmed.
- **Graphs show the real thing.** They use the same functions as the sound: filter and EQ curves, envelope, distortion, compressor. The filter and EQ curves can be dragged.
- **Knobs:** drag up or right, Shift for fine steps, double-click to reset, right-click to type a value. The mouse wheel always scrolls the page and never changes a value.
- **Sequencer steps:** click for on or off, drag up or down for the note, drag sideways to move it to another step (the two trade places; with Ctrl it is copied), right-click to select without changing.
- **The computer keyboard and the on-screen piano play the selected voice.** A key lets go even if it is released in a text field or another window.
- **Remembered between launches:** text size, theme, window size, open sections, mixer height, audio and MIDI device, each controller's map, sample rate and buffer, and how the mix and each track are recorded.
- **Voices come first,** in a section that folds. Each track has the number (click to select), preset, Save, More…, mute, solo, Rec, Loop, length, a picture of the loop and ×. Folded, the header still tells how many voices there are and which one is shown.
- **The mixer stays at the bottom:** an upright fader with a meter, pan, mute and solo per voice. In a low or narrow window, or when *Tall mixer* is off, it is a row of sliders. The recorder for the full mix is beside the faders, or below them when there is no room.
- **Nothing sounds at the start.** The transport stands still until Play, unless a preset was named on the command line.
- **Play in the top bar drives everything:** all loops, all sequencers that are on, and the click. **Play on the sequencer card** is for that sequencer: it switches it on and starts it at step 1, or joins what is playing already. Its Stop leaves other loops and sequencers playing.
- **Mapping mode** outlines everything that can be assigned and marks what is. Nothing on the panel can be changed by accident meanwhile. A voice's sound controls are assigned for the selected voice unless *Voice N only* is chosen; those on tracks and in the mixer are for their own voice.
- **Problems are shown in the top bar** in plain words: no sound card, a preset that can't be saved, and so on.

### Controller maps

A map says what a controller has and what each control does. It is a JSON file, so that people can edit and share it. Device facts are only in these files, never in the code.

- **Which map:** by default, the one with a `ports` entry that is part of the device's port name. The user can choose another one per device, or none. A device without a map gets one when something is first assigned.
- **Files:** `maps/` in the source, installed to `share/synth/maps`, holds the factory maps. The user's are in `~/.local/share/synth/maps`. A change to a factory map is saved there under the same name and takes its place; throwing it away brings the factory map back.
- **Pickup:** a fader or knob does nothing until it reaches or passes the value on the screen. The top bar then says which way to move it.
- **Buttons** switch a switch, step through choices, start an action, or put a value back to its default. Faders and knobs move values and choices.
- **Notes:** a controller whose map says `"plays_notes": false` never plays notes. One that does keeps playing all keys that aren't assigned.
- **Lights** show the state of their target, and only changes are sent, at most 16 per frame. All go out when the program ends, and all are sent again when the device is plugged back in.

```json
{
 "name": "My controller",
 "ports": ["Part of the port's name"],
 "start": ["F0 47 7F 4F 62 00 01 00 F7"],
 "plays_notes": false,
 "pickup": true,
 "colors": {"red": 5, "white": 3},
 "lights": {"pad": {
  "dark": {"channel": 1, "value": 0}, "off": {"channel": 2, "value": "color"},
  "on": {"channel": 7, "value": "color"}, "active": {"channel": 7, "value": "color"}}},
 "map": {"Fader 1": "voice1.mixer.level", "Pad 1-1": {"target": "voice1.select", "color": "white"}},
 "controls": [{"name": "Fader 1", "control": 48}, {"name": "Pad 1-1", "note": 56, "light": "pad"}]
}
```

`start` holds SysEx messages to send when the device is connected. `lights` says which message shows each state: `dark` (it can do nothing now), `off`, `on` and `active` (such as the step that plays, always white). `"color"` sends the assignment's color, or one that suits the target. A control has a `note` or a `control` number, a `channel` if it isn't 1, and a kind of `light` if it has one. `start`, `colors`, `lights` and `light` may be left out.

**Targets.** `voice1` to `voice8`, or `selected` for the selected voice:

| Id | What |
|---|---|
| `voice1.mixer.level`, `.pan`, `.mute`, `.solo` | The mixer |
| `voice1.loop.record`, `.on`, `.clear`, `.bars`, `.quantize` | The loop |
| `voice1.preset.next`, `.previous` | Presets |
| `voice1.steps.1` to `.32` | Sequencer steps |
| `voice1.steps.record`, `.rest` | Record keys into the steps, and leave a step silent |
| `voice1.select` | Select it (not with `selected`) |
| `voice1.<group>.<parameter>` | Any parameter, with the names used in preset files, such as `selected.filters.lp.cutoff` |
| `mix.record`, `mix.play` | Record the full mix, and play the recording |
| `master.level`, `transport.play`, `transport.tempo`, `transport.click`, `transport.panic`, `voices.add`, `voices.remove` | For all voices |

---

## 5. Project layout

```
synthia/
  CMakeLists.txt
  guix.scm          # package definition, also the dev environment
  guix_run.scm      # build if needed, then run
  .guix-channel     # optional, if published as a channel (Phase 7)
  data/             # synth.desktop, icon
  docs/             # screenshot
  presets/          # factory presets, one voice each; setups/ holds the factory setups
  maps/             # factory maps for controllers
  src/
    core/       parameters and their text, shared values, smoothing, files
    engine/     audio engine, worker pool, final mixer, ring buffer, WAV files
    voice/      voice, voice manager
    modules/    oscillator, noise, mixer, filters, amp, envelope, LFO
    fx/         effect base, delay line, distortion + bitcrusher, compressor + EQ,
                chorus + flanger + phaser + tremolo, delay + reverb
    notes/      held notes, arpeggiator, sequencer, loop, clock, step rates
    tape/       recorder, WAV and MIDI files
    control/    controller maps, targets, and the mapper between them
    midi/       ALSA input, and output for lights
    presets/    preset files and the preset store
    gui/        layout, theme, analysis and prefs (no window needed, so they are tested);
                widgets, cards, tracks, tape panel, mapping bar and app (drawing)
    standalone/ main, audio output, display scale, synth-render
    plugin/     DPF front end, host parameters
  third_party/  doctest, imgui, inter (license), nlohmann
  tests/
  tools/        make_font.py
```

## 6. Phases

**Status:** Phases 1 to 7 are built. Phase 8 is partly built: the plugins make sound, take MIDI and automation, follow the host's tempo and save their state, but don't host the panel yet. Checks that need real hardware or a DAW (long listening tests, a real MIDI keyboard, plugin validators) are still open.

Each phase ends with something you can run and hear. Don't start the next one until the current one passes its checks.

**GUI grows with the engine.** Every module is finished only when it has three things: the DSP, its panel in the GUI (knobs, switches, mode buttons) and its graph. Phase 1 builds the window shell and the shared widgets; each later phase adds the panels for the modules it builds, in the place the design gives them.

**Definition of done for any module:**
- DSP works and passes its unit test.
- Its panel is in the window, colored by type, with every parameter from section 4.
- Its graph is drawn and follows the knobs.
- Moving its controls never causes dropouts.

### Phase 1: One voice makes sound, with the GUI shell

- CMake project with an `install` target, and a `guix.scm` package definition (section 6a) that builds it. Day-to-day work happens inside `guix shell -D -f guix.scm`.
- Audio engine with an output stream at 48 kHz.
- MIDI input on one channel.
- One Voice with oscillator (sine, saw, square), ADSR envelope and amp.
- **GUI shell:** Dear ImGui window (SDL2 + OpenGL 3) with the top bar (engine sample rate, buffer and latency; preset area as a placeholder), the shared MIDI bar, and the voice panel with the signal-flow area.
- **Shared widgets:** knob (with value, unit and double-click reset), on/off switch, mode buttons, graph widget (drawing a curve from a function), module card with type color, and the signal and modulation arrows (ImGui draw list).
- **Parameter binding:** knobs are generated from each module's `params`; each change is one lock-free write that the audio thread picks up in its next block.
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
- **GUI:** a switch for spreading voices over several cores, and the engine's CPU load in the top bar.

**Done when:** all ten work per voice, each with its card and graph; on the ThinkPad X1 (on battery too), 8 voices running all effects at a 256-sample buffer play for 10 minutes without dropouts; and parallel output matches serial output sample for sample. If that fails, optimize the slowest effect (often reverb), or share delay and reverb after the final mixer, and note the decision.

### Phase 5: Note sources

- Arpeggiator per voice.
- 32-step sequencer per voice with per-step note, velocity and gate.
- Shared tempo clock that both use, and the note-source merging from section 4 (keyboard + sequencer → held notes → arp or mono logic), with Retrigger/Legato and glide.
- **Panels:** arpeggiator card (patterns, rate, octaves, gate, swing, hold) and sequencer card in the voice panel. Every sequencer setting is a real control: on/off, play/stop, BPM, length, rate, direction, swing, pattern copy, paste and clear, plus the step grid with note names and the step editor (on, note, velocity, gate). Trigger mode and glide sit with the envelope.

**Done when:** the arp and sequencer stay in time with each other for several minutes, steps can be edited while playing, and switching patterns doesn't drop notes.

### Phase 6: Presets

- JSON save and load (`nlohmann/json`) for the voice count, every voice and the final mixer.
- Presets per voice, setups, and the preset list with categories (section 4).
- 89 factory presets besides Init, and 22 setups: grooves, stacks and chords.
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
  - Roughly 80 parameters per voice, 633 in total. Parameters use stable IDs of the form `v{voice}.{module}.{param}` (e.g. `v3.lp.cutoff`), hashed to a fixed number for formats that need integers; the mapping is frozen once released.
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
- `native-inputs`: `pkg-config`, CMake and the compiler.
- `inputs`: SDL2, Mesa (OpenGL), ALSA and the X11 libraries.
- `license`: the synth's own license (**GPL-3.0-or-later**, see below), plus each vendored library's license.

**Rules:**

- Prefer Guix's packages over vendored copies. Vendor only small libraries that are compiled into the program (Dear ImGui, nlohmann/json, doctest).
- No network access during the build: every dependency is a Guix input or in `third_party/`.
- `make install` puts the binary in `bin/`, presets in `share/synth/presets`, and the desktop entry and icon in `share/applications` and `share/icons`.
- The app finds its presets relative to its install prefix, and stores user presets in `~/.local/share/synth/presets`.
- Render tests run inside the build (no sound card needed); tests that need audio hardware are skipped there.

**License:** the synth is **GPL-3.0-or-later**. Every dependency (Dear ImGui, nlohmann/json, doctest, SDL2, alsa-lib under LGPL, DPF, the Inter font under the OFL) is compatible with it. Each source file carries an SPDX header.

**Commands:**

```
guix shell -D -f guix.scm     # development environment
guix build -f guix.scm        # build and test the package
guix package -f guix.scm      # install it into your profile
```

**Later, optional:** publish a small personal channel (a git repository with `.guix-channel` and the package module), so both machines get it with `guix pull` and `guix install synth`. Submitting to Guix itself would mean unbundling every vendored library first.

---

## 7. Testing

- **Unit tests** (doctest) for each module, using the ranges and defaults in section 4: a known input gives the expected output (e.g. low-pass at 1 kHz attenuates 10 kHz by the expected amount; envelope reaches sustain at the right time).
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
| Waking worker threads adds jitter, causing dropouts at small buffers | Serial fallback below a threshold; spin-then-sleep waits; real-time priority for workers; measure at 64–256 samples |
| Laptop power saving or thermal throttling | Test on battery; recommend 256-sample buffers on the laptop; the CPU load in the top bar shows headroom |
| Plugin GUI misbehaves in some hosts (resizing, focus, high-DPI) | Keep the panel's code free of SDL so DPF can host it; test in several DAWs |
| Package build breaks while the app still runs in `guix shell` | Build the package at the end of every phase, not just at the end |
