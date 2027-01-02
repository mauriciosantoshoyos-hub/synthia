# Synthia spec

A multitimbral, polyphonic software synthesizer with 1–16 tracks (one to start with), written in C++ for Linux (Guix, X11), Windows and macOS.
Each track is a self-contained synth with its own settings, note sources and effects, and plays 1–8 notes at once.
The design reference is the "Synth UI" canvas and the "Simple synth routing" whiteboard.

---

## 0. Glossary

The same words are used in this spec, the code and the panel.

| Term | Meaning |
|---|---|
| **Track** | One complete synth with its own settings, note sources, effects and loop, and its row in the Tracks section. There are up to 16. Plays one note at a time, or several. |
| **Track color** | The color that stands for a track in the mixer, the song and the visualizer. |
| **Track name, track note** | What the user calls a track, and a remark about it. Both are optional. The code says `TrackLabel` and `remark`, because its notes are those that a track plays. |
| **Notes** | How many notes a track plays at once, 1–8. A setting of the track, not of its preset. |
| **Note copy** | Everything that one sounding note needs for itself: oscillator, noise, mixer, filters, envelope and amp. A track has as many as its Notes setting says. `NoteCopy` in the code. |
| **Badge** | "×5" beside the title of a part that exists once per note. |
| **Polyphonic, monophonic** | Playing several notes at once, or one. Said of a track, by its Notes setting. |
| **Module** | One mono stage of a track's sound path or a modulator, such as the oscillator or an LFO. |
| **Effect** | One of the ten stereo stages after the amp. |
| **Parameter** | One setting, with an id, range, default, unit and curve. `ParamInfo` in the code. |
| **Held notes** | The notes a track is holding, whatever holds them: a key, the pedal, the arpeggiator's Hold, or the sequencer. |
| **Step** | One position in the sequencer's pattern, or one tick of the arpeggiator. |
| **Row** | One note of every step. A step plays all its rows together, so they make a chord. A track has as many as it plays notes. |
| **Resting row** | A row beyond the Notes setting that still has notes. It is grey and silent. |
| **Gate** | How long a step's note lasts, as a share of the step. 100% ties it to the next step. |
| **Swing** | How late every second step comes, as a share of a step. 33% is a triplet feel. |
| **Transport** | The shared play/stop state. Loops, sequencers and the click follow it. |
| **Loop** | Notes that a track recorded and repeats, 1 to 64 bars. A track has eight, called A to H. One is chosen: the track's row shows it, and Rec fills it. `Looper` in the code. |
| **Band** | A third of an octave. The visualizer splits what we can hear into 31 of them, from 20 Hz to 20 kHz. |
| **Range** | A part of what we can hear that musicians have a name for: Deep bass, Bass, Low mids, Mids, Presence, Highs. |
| **Usual level** | How loud a band is in finished songs, compared with the others. |
| **Gap** | Bands that are much softer than usual. |
| **Song** | A timeline that says which track plays which loop, and when. |
| **Lane** | A track's line on the timeline. |
| **Block** (on a lane) | A piece of the song: one loop, or the sequencer, for a number of bars. `SongBlock` in the code. |
| **Shape** (of a block) | What happens to a block while it plays: fade in, fade out, level, and a filter and a pan that move from one place to another. `ClipShape` in the code. |
| **Marker** | The line on the timeline that shows where the song is, and where Play begins. |
| **Keyframe** | Where a mixer fader stands at one place in the song. Between two keyframes the fader moves by itself. `FaderKey` in the code; all of a fader's are its `FaderCurve`. |
| **Song mode** | While it is on, tracks play what lies on their lanes, and faders follow their keyframes. |
| **Click** | The metronome. |
| **Recording** | A file with the sound of the full mix or of one track (WAV), or the notes of one track (MIDI). |
| **Full mix** | Everything that leaves the final mixer: all tracks with their levels, and the limiter. |
| **Controller** | A MIDI device with buttons, pads, knobs or faders. |
| **Control** | One button, pad, knob or fader of a controller. |
| **Target** | Something in Synthia that a control can work, with an id such as `voice1.mixer.level`. |
| **Assignment** | One control paired with one target. |
| **Map** | A file with a controller's controls, lights and assignments. |
| **Bank** | Tracks 1–8 or 9–16: those that a controller with eight of everything works now. |
| **Slot** | One of the eight places of a bank. Slot 3 is track 3 or track 11. |
| **Mapping mode** | Clicks on the panel choose targets, and the next control that is used gets the target. |
| **Trigger mode** | Retrigger restarts the envelope on every note. Legato slides between overlapping notes. |
| **Tail** | What an echo or reverb still plays after its input went quiet. |
| **Block** (of audio) | The stretch of audio rendered in one go, 64 to 1024 samples. |
| **Panel** | The program's window. |
| **Help mode** | Clicks on the panel explain things instead of using them. |
| **Topic** | What the help says about one thing, with an id like a target's. |
| **Sign** | The small drawing on a button. A word has the same sign everywhere. `Icon` in the code. |
| **em** | The height of the panel's text. All sizes in the panel are multiples of it. |
| **Preset** | The sound of one track: its modules, effects, arpeggiator and sequencer pattern. |
| **Setup** | All tracks together with their loops, the song, the track count, routing, tempo and final mixer. |
| **Category** | The kind of sound a preset is: Bass, Leads, Keys, Plucks, Pads, Sequences, Drums, Effects or Other. |
| **Factory preset** | A read-only preset or setup that comes with the program. The user's own are **user presets**. |
| **Project** | A folder with one piece of music: `project.json`, which brings everything back, and files for other programs. |
| **Export** | To save as a folder of files: *Save Project* for everything, *Export Track* for one track. |
| **Mic track** | A track whose sound comes from a microphone. It plays takes and no notes. |
| **Take** | One recording from the microphone, as long as the loop it was made for. Each loop of a mic track, A to H, has room for one. |
| **Edit** | A change to a recording or a take, made in the **sound editor**. The original always stays. |
| **Piece** | A stretch of the original that an edited sound plays, with its loudness and direction, or a stretch of silence. `SoundPiece` in the code. |
| **Delay** (of the microphone) | How much later a voice arrives in Synthia than the singer heard the music. |

---

## 1. Goals

- Play from a MIDI keyboard with low enough latency to feel responsive (target ≤ 10 ms buffer).
- 1–16 independent tracks (one to start with), each with its own sound and loop, and 1–8 notes at once.
- Tracks render in parallel across CPU cores, so 16 tracks with all effects run on a laptop (ThinkPad X1).
- Every module from the design: oscillator, noise, mixer, three filters, amp, envelope, two LFOs, ten effects, arpeggiator, 32-step sequencer, presets, final mixer.
- Plugin versions (VST3, CLAP, LV2) built from the same core, in Phase 8.
- A desktop panel matching the design, with live graphs and an output scope, built alongside each module rather than at the end.

### Non-goals (for now)

- Packages for single Linux distributions other than Guix, and installers for Windows or macOS.
- Plugins for Windows and macOS.
- Different settings for the notes of one chord. All copies share the track's settings.

---

## 2. Stack

| Part | Choice | Notes |
|---|---|---|
| Language | C++20 (a plain subset) | Classes, `std::array`, templates where they help. No exceptions, allocation or locks in the audio path. |
| Build | CMake + GCC or Clang | Release builds with `-O2`. |
| Audio I/O | SDL2 | Callback-based output stream. SDL picks PipeWire, PulseAudio, JACK or ALSA; WASAPI on Windows; CoreAudio on macOS. |
| MIDI | ALSA sequencer (`alsa-lib`); WinMM on Windows; CoreMIDI on macOS | Read on its own thread. Devices can be plugged in at any time. With ALSA and CoreMIDI they can be shared with other programs; on Windows, often only one program can open a device. |
| Plugins | DPF (DISTRHO Plugin Framework, ISC) | Phase 8. Builds VST3, CLAP and LV2 from one plugin class. |
| GUI | Dear ImGui on SDL2 + OpenGL 3 (standalone); on DPF's OpenGL window (plugins) | Immediate-mode, redraws every frame. Knobs, graphs and the scope are our own, in `gui/widgets`. |
| Font | Inter, built into the program | The same text on every system. |
| Presets | JSON with `nlohmann/json` | One file per preset or setup. A step's further rows are its `chord`. The files keep their old key `voice` for a track. In setups, projects and exported tracks, a track's `name` is that of its preset; the user's own name and note are its `title` and `remark`, which are left out while empty, and its `color` is written like `#2f80e4`. |
| Tests | doctest | |
| Packaging and dev environment | Guix: `guix.scm` package definition | `guix shell -D -f guix.scm` gives the development environment; `guix build -f guix.scm` builds and tests the package. Use Guix's own packages for SDL2, Mesa, ALSA and X11; the small libraries are vendored in `third_party/`. See section 6a. On Windows, `start_win.bat` makes a portable folder; see section 6b. On macOS, `start_macos.command` makes an app; see section 6c. For other Linux systems, `tools/release_linux.sh` makes one folder that holds everything. |

## 3. Architecture

```
MIDI in ──► Track manager ──► Track 1 ──┐
              (route by        Track 2 ──┤
               channel or        ...     ├──► Final mixer ──► Audio engine ──► sound card
               round robin)    Track N ──┘      (track levels and pan,
                               N = 1–16,         master, limiter)
                               rendered in parallel
```

Each **Track** contains, in signal order:

```
Arp / Sequencer ──► note + gate
                       │
   Oscillator ─┐       ▼
               ├─► Mixer ─► LP / HP / BP (parallel) ─► Amp ─► 10 effects (series) ─► Track out
   Noise ──────┘
   Modulation:  LFO 1 → pitch   LFO 2 → filter cutoff, amp volume   Envelope → amp volume
```

### Rules

- **The engine is a library.** `synth_core` holds all DSP, tracks, note sources and presets, and knows nothing about SDL, ALSA or DPF. It takes MIDI events and a block size, and returns audio. The standalone app and the plugins are thin front ends around it, so no phase paints itself into a corner.
- **The GUI talks to the engine only through parameters and messages.** Every parameter is one lock-free shared value that any thread may read or write. Notes and Panic are messages in a queue. The GUI never touches playing state, so the same panel code can run in the standalone app and inside a DAW.
- **A parameter's table is its only definition.** Range, default, steps and choice names live in `ParamInfo`, and the panel, presets and plugin parameters all come from it.
- **Parameter IDs are stable** once released, because DAWs save automation and projects by ID.
- **Threads:** audio (SDL callback, or the host's audio thread in a plugin), a pool of track workers, MIDI, GUI (main thread). Only the audio thread and the track workers touch DSP state. Controllers are handled on the MIDI thread, which sets parameters directly; what needs the panel (presets, adding a track) waits for the GUI thread, and so do the lights. Those two share a lock that the audio thread never takes.
- **Track count is a setting (1–16).** Tracks live in a fixed array of 16 (`kMaxTracks`), as many as there are MIDI channels, preallocated at startup; changing the count only turns tracks on or off, never allocates. Inactive and silent tracks cost nothing.
- **Parallel track rendering.** Tracks share nothing until the final mixer, so each block they render in parallel:
  - A pool of worker threads (up to cores − 1, at most 7) is created at startup, never during playback, and runs at real-time priority where the system allows (`SCHED_FIFO` for the `audio` group). Between blocks they sleep on an atomic, so an idle synth uses no CPU.
  - Each block, the audio thread publishes the block's work, workers claim tracks with an atomic counter, render into their track's own buffer, and the audio thread renders tracks too, then waits on an atomic counter (spin briefly, then sleep, so that a real-time audio thread can't keep the workers off the processor). No mutexes, condition variables or allocation in this path. The job number, item count and next item share one atomic word, so a worker that wakes up late can't take work from a job it doesn't know.
  - The final mixer sums the track buffers on the audio thread after all tracks finish.
  - Below a threshold (e.g. 2 active tracks of one note, or small blocks), render on the audio thread alone, since waking workers costs more than it saves.
  - In a plugin, the DAW already runs tracks on other cores, so there the synth starts no threads of its own.
  - Each track's output is identical whether rendered serially or in parallel (tested).
- **Recording never disturbs the sound.** The audio thread only puts samples and notes into lock-free queues that hold five seconds, and takes playback from another. One file thread does everything else. A recording starts and ends on a block, and several can run at once. The WAV header is brought up to date twice a second, so after a crash the file still plays. A plugin has no recorder.
- **Block processing, exact timing.** The audio callback asks for one block. Inside it, notes, sequencer steps and arpeggiator steps start on their exact sample. Live MIDI is played one block late, which keeps the time between notes exact.
- **What each note has, and what a track shares.** Oscillator, noise, mixer, filters, envelope and amp exist once per note. The knobs belong to the first copy, and the others take over its settings before every block. LFOs, effects and the output exist once per track. The LFOs run on by themselves, so all notes sway together, and one distortion or reverb takes the whole chord, as in most synthesizers.
- **One note is exactly one note.** With Notes at 1, the sound is sample for sample what it was before tracks could play chords.
- **Headroom for chords.** The sum of the notes is divided by the fourth root of their added envelope power, so four full notes come out 3 dB louder than one instead of 6 dB. A single note is never touched.
- **A silent track sleeps.** It renders nothing until the next note, once its envelope and tails have ended. When it wakes, it takes over any settings that changed meanwhile at once.
- **Nothing clicks when a setting changes.** Continuous values glide over about 5 ms, choices (wave, distortion mode, phaser stages) crossfade, and reverb sizes glide like tape. Tests change them in mid-note and measure the largest step.
- **A fault stays small.** If a track ever produces an invalid number, that block is silent and the track starts afresh.
- **Mono, then stereo.** Oscillator → noise → mixer → filters → amp run in **mono**. At the start of the effects chain the signal is copied to two channels, and every effect is stereo in, stereo out. Each track therefore outputs **stereo**, and the final mixer pans and sums stereo tracks.
- **No allocation, locks or system calls in the audio callback.** Preallocate every buffer (delay lines, reverb) at startup for the largest buffer size and sample rate. The GUI and MIDI threads each send notes through their own single-producer, single-consumer lock-free ring buffer that the callback drains at the start of each block.
- **Visual data flows back** the same way: the audio thread writes scope samples and levels into a lock-free ring buffer; the GUI reads it each frame. The visualizer has a second one, with the mix and every track, which is only filled while its section is open.
- **All playing state lives in the Track.** No globals. Oscillator phase, filter memory, envelope stage and effect buffers belong to the track instance.
- **Parameters are smoothed** (one-pole, about 5 ms) to avoid clicks when knobs move. Switches fade in and out the same way.
- **One `Module` interface.** Each module implements `process(AudioBlock& io, const Context&)`, `reset()` and `prepare(sampleRate, maxBlock)`. `AudioBlock` holds 1 or 2 channel pointers and a frame count: sound-path modules take mono blocks, effects take stereo blocks. Each module exposes a table of `ParamInfo` (id, name, min, max, default, unit, curve, automatable), so the GUI, presets and plugin parameters are generated from it.

---

## 4. Module reference

Ranges and defaults are decisions for v1; change them here if they don't sound right. **Where the design files (whiteboard, UI mockup) differ from this spec, this spec wins.**

**Knob curves:** frequencies and times use logarithmic knobs; levels in % are linear; gains are in dB. Every parameter has an `automatable` flag (see Phase 8).

### Note input

| Module | Parameters |
|---|---|
| MIDI input (shared) | Device: one, or all connected hardware (default). Ports of other programs are only heard when chosen, because some send notes that aren't meant as music, such as Lampboard's, which light a controller's buttons. Routing: the selected track (default), by MIDI channel (channel N → track N, and channels without a track are ignored), round robin, or layered (every track plays every note, so that sounds stack up). With the selected track, a key that goes up always ends its note, even after another track was selected. When a device disappears, its keys and pedal are let go; the other devices play on undisturbed. A change of routing lets go of all keys, because their note-offs would go elsewhere. |
| Track manager | Track count 1–16 (the program starts with 1, the plugins with 2). Round robin prefers a silent track, then one that is only releasing, then one that only the pedal holds, then takes the oldest note. Pitch bend, mod wheel and pedal then act on all tracks. Tracks that are switched off keep following the controllers, so they are in tune when they come back. |
| Notes (per track) | 1–8, default 1. **At 1,** the last key wins (see mono note logic below). **From 2,** every note gets a copy. A note that is played again takes the copy it has. Otherwise a silent copy is taken, then the quietest that fades out, then the one with the oldest note; the new note takes over at the level of the old one, so nothing clicks. Letting go of a key ends only its note. With fewer notes, the copies that are too many fade out. Loading a preset leaves Notes alone; setups store it, and files without it mean 1. |
| Sequencer (per track) | On/off; 32 steps with 8 rows; per row of a step: on, note (0–127), velocity (1–127), gate (10–100% of a step); length 1–32 steps; rate 1/4, 1/8, 1/16, 1/32 (+ triplets); direction: forward, reverse, ping-pong, random; swing 0–75%; patterns saved per track, and can be copied between tracks. Each note of the track plays one row. Rows beyond that keep their notes, are silent, and play again when Notes is raised. |
| Recording steps (per track) | While the sequencer runs, a key fills the nearest step with its note and velocity, and how long it was held becomes the gate, one step at most. A key that comes a little early isn't heard a second time when its step arrives. In random order, the step that plays now is filled. While the sequencer stands still, each key fills the step at the cursor, keeps its gate, and moves the cursor on; after the last step comes the first. A rest makes the step silent and moves on. When the track plays several notes, keys that are down together make a chord: the first one replaces what was on the step, the others fill the next rows, and the cursor moves on when all are up. All keys go to the track that records, whatever the routing. Selecting another track ends the recording. |
| Loop (per track) | On/off, record; eight loops, A to H, each with its own length and snapping; length 1, 2, 4, 8, 16, 32 or 64 bars; notes move to the nearest 1/8, 1/16 (default) or 1/32, or stay as played. Holds 2048 notes. Recording adds to what is there, round after round. A note joins the loop when its key goes up, and is first repeated on the next round. Recording takes the notes of keys, not those of the sequencer or the loop itself. It selects the track, switches its loop on and starts the transport. Stopping the transport stops recording. The loop plays through the arpeggiator, like keys do. |
| Song (shared) | On/off; repeat; a lane per track with up to 128 blocks, up to 999 bars. A block starts on a bar and plays its loop, or the track's sequencer, from the beginning, and repeats it until the block ends. Notes that are longer are cut there. **While the song is on,** a track plays only its lane: the switches of loops and sequencers don't matter. Keys, and the arpeggiator with them, always play. At the end of the last block the transport stops, or starts over with Repeat. Playing a loop or a sequencer by its own button switches the song off. Recording a loop while the song plays lines up with the block that plays it; if the lane is free there, a block appears. Its own buttons: Play begins at the marker, or at bar 1 if that is behind the end, and switches Song mode on; Pause leaves the marker where the music was, on the nearest sixteenth; Stop puts it back where it was, and at the second press at bar 1. Moving the marker while the song plays goes on from there, but not while the song is being recorded. In a plugin the song follows the host's place and never stops the host. |
| Click (shared) | On/off; a click on every beat while the transport runs, higher on the first of a bar. It isn't part of a setup. |
| Microphone (mic tracks) | See [Mic tracks](#mic-tracks). |
| Arpeggiator (per track) | On/off; pattern: up, down, up-down, random, as played; rate 1/4–1/32 (+ triplets); octaves 1–4; gate 10–100%; swing 0–75%; hold (latch); chord: none, fifth, major, minor, 7th, minor 7th, sus 4, built on every note it gets. It plays what the keys, the loop and the sequencer hold. A sequencer step then lasts until the next one, whatever its gate, and starts the arpeggio anew if there is room for more than one of its notes |
| Shape of a block | Fade in and fade out (in sixteenths, never overlapping), level −30 to +6 dB, a filter and a pan, each with a place at the start and one at the end of the block, and a straight way in between. The gain of a fade is the square of how much of it has passed. The filter is one control: below 0 a low-pass that closes from 20 kHz to 120 Hz, above 0 a high-pass that opens from 20 Hz to 5 kHz, and nothing in the middle. All of it acts on the sound **before the track's effects**, so echoes ring on after a fade. Notes that still sound after the block keep its last level until they are gone; a new key starts afresh. Without a shape, the sound is bit for bit the same. |
| Keyframes of a fader | For each track's fader and the master: up to 512, on sixteenths, −60 to +6 dB in steps of 0.1. Straight lines in decibels between them; before the first and after the last, the fader stands still. They count in Song mode. While the song plays, they move the fader, in blocks of at most 128 samples. While it stands still, the fader goes where they want it only when the marker or a keyframe changed, so that it can be moved by hand first. After the song, faders wait until the last echo is gone before they go back. Files of the full mix have all this; files of single tracks are from before the faders. |
| Recorded fader moves | While *Record fader moves* is on and the song plays, a fader that somebody moves, with the mouse or a controller, is not pulled away. It counts as let go after 0.6 s without a move. Then the move replaces the keyframes that it went over, with as few as needed to stay within 0.4 dB, and the fader goes back to its old line within a beat. Other faders keep theirs. While the song stands still, a moved fader gets a keyframe at the marker. |
| Clock (shared) | Tempo 40–240 BPM (standalone: internal, with play/stop; plugin: follows the host's tempo and transport). Sequencers and arps of all tracks use it. Starting the transport goes back to step 1. The step a sequencer plays depends only on the place in the song, so sequencers that start at different times agree, and a plugin plays the right step wherever the host starts. Arpeggiators keep running on the beat while the transport is stopped, and a new chord starts from its first note. |

**How note sources combine (per track):**

```
MIDI notes ──┐
             ├──► held-note set ──► Arpeggiator (if on) ──► mono note logic ──► Track
Sequencer ───┘    (both merged)       or straight through
```

- Keyboard and sequencer notes are merged into one set of held notes. The sequencer acts like a second pair of hands: each step "holds" its note for its gate length.
- **Arp on:** it plays through the held-note set. So a sequenced pattern can be arpeggiated, and playing over a running sequence adds notes to the arp.
- **Arp off:** with one note, mono note logic picks from the held-note set. With several, every held note sounds, the newest first.
- **Mono note logic:** last note wins; releasing it returns to the most recent note still held. **Trigger mode:** Retrigger (default; every new note restarts the envelope) or Legato (overlapping notes change pitch without restarting it). **Glide** 0–2 s (default 0), applied only to overlapping notes in Legato mode. With several notes, Legato and glide make a new note slide from the last one, which goes on by itself.

**MIDI expression (per track, on that track's channel):**

| Message | Effect |
|---|---|
| Velocity | Scales amp level by velocity sensitivity 0–100% (default 50%); also moves filter cutoff by 0 to +4 octaves (default 0; one "Vel" knob in the Filters group header, applied to all active filters) |
| Pitch bend | ±0–12 semitones (default ±2) |
| Mod wheel (CC1) | Scales LFO 1 depth from 0 to 100% of its setting (default: when no mod wheel has been seen, LFO 1 runs at full depth) |
| Sustain pedal (CC64) | Holds released notes in the held-note set until the pedal lifts |
| All notes off (CC123), All sound off (CC120) | Fade the track out within 5 ms and clear its tails. With routing by channel, only the track on that channel. The Panic button does this for all tracks and stops the transport. |
| Reset all controllers (CC121) | Centers pitch bend, lifts the pedal, and gives LFO 1 its full depth back |
| Aftertouch, other CCs | Ignored in v1 |

### Mic tracks

*Add a mic track* makes one. It has the preset list, filters, Amp, LFO 2, effects, mixer and song lane of every track. In place of notes, oscillator, noise, mixer, envelope, LFO 1, arpeggiator and sequencer there is the microphone. A track is of one kind for good.

```
Microphone ─► (Hear me) ─┐
                         ├─► LP / HP / BP ─► Amp ─► 10 effects ─► Track out
Take that plays ─────────┘
```

1. **Rec records one round** of the chosen loop and then stops by itself. If the transport stands still, four clicks count in first, and Play skips them. A second press on Rec stops earlier.
2. **A take is dry.** Filters and effects work when it is played, so they can be changed afterwards.
3. **Recording again makes a new take,** which begins as a copy of the old one. Only what is sung over is replaced, with a crossfade of 5 ms at both ends. The take before can be brought back, also after Clear.
4. **Recordings are moved back by the Delay.** *Automatic* guesses it: two blocks on the way to the speakers, and what waits on the way in. *Measure* plays five clicks and listens for them; at least three have to agree within 3 ms.
5. **While a take is recorded, the old one is silent.** The singer hears themselves only with *Hear me*. It is off at first, never saved, and ended by Panic, because it can howl.
6. **A take keeps its speed.** At another tempo it starts with each round and is cut or followed by silence. The panel says at which tempo it was sung.
7. **In the song,** a block with the take appears where it was recorded, as with notes. A new mic track gets a loop as long as the song, up to 64 bars, or 8 bars.
8. **One mic track records at a time.** Keys never reach a mic track, and round robin passes it over.
9. **The microphone is open only while there is a mic track.** One input of the device is used, not a mix of all: a microphone in the first socket of an interface would lose half its level.
10. **Two devices, two clocks.** About two blocks of sound wait between the microphone and the engine. If that drifts by a quarter of a block, it is read up to 0.4% faster or slower until it is back in the middle.
11. **Takes are files of their own:** mono, 32-bit float WAV, named by the time and the loop. Setups keep theirs in `setups/<name>.takes/`, and projects in `takes/`. The JSON says `"mic": true` on the track, and `"take": {"id", "bpm"}` on a loop.
12. **In a plugin,** a mic track stays silent. A DAW has audio tracks for that.
13. **Takes can be edited;** see below.

### Sound editor

*Edit* stands next to every picture of recorded sound: at each mic track, and at the full mix. A double-click on the picture opens it too, and so does a right-click on a take's block in the song.

1. **An edited sound is a list of pieces** of the original. The original's samples are never changed, so Undo goes all the way back, and editing an hour takes no longer than editing a second.
2. **What it can do:** keep only a part, cut it out, silence it, copy and paste it over another place, 2 dB louder or quieter, as loud as possible (1 dB below the limit), fade in, fade out, reverse. For a take also: 10 ms earlier or later, and choosing parts exactly on the beat.
3. **Without a chosen part,** loudness and Reverse work on everything, and the fades run from the beginning to the line or from the line to the end. The other tools need a part.
4. **No edit clicks.** Where pieces meet that didn't belong together, each fades for 2 ms. Where only the loudness jumps, it glides.
5. **A take keeps its length,** so that it still fits its loop. Every edit makes a new take, which the track plays at once. *Undo* in the editor steps through the edits; the Undo at the track still brings back the take from before the last recording.
6. **A recording of the mix keeps its file.** It is played with its edits, and *Save as a new recording* writes them to a file whose name ends with `-edited`, in the original's quality. If another recording is chosen, a new one begins, or the program ends, unsaved edits are saved like that by themselves.
7. **While a take or the mix is being recorded,** it can't be edited.
8. **Keys in the editor:** Space plays, Delete cuts out, `Ctrl` with Z, Y, C, X, V and A as everywhere, Escape closes it. The wheel zooms, and with Shift it moves sideways.

### Sound path (mono, once per note)

The track is **mono from the oscillator to the amp**, and **stereo from the start of the effects chain** (section 3).

| Module | Parameters |
|---|---|
| Oscillator | Wave: sine, saw, square (PolyBLEP saw and square); pitch from note, 20 Hz–20 kHz; octave −2…+2; fine ±100 cents |
| Noise | On/off; color: white, pink, brown. (Its level is set in the mixer.) |
| Mixer | Oscillator level 0–100% (default 80%); noise level 0–100% (default 0%) |
| Filters | Low-pass, high-pass and band-pass from one state-variable filter (TPT/Cytomic SVF) per track section, each with on/off, cutoff 20 Hz–20 kHz and resonance 0–100% (Q 0.5–20). Active filters run in parallel; their outputs are summed and scaled by 1/N, where N is the number of active filters. **All three off:** the mixer signal passes straight through to the amp. |
| Amp | Gain −24 to +12 dB (default 0). It also sets how hard the effects are driven. Envelope, velocity and LFO 2 act here. |
| Track output | Level −24 to +18 dB (default 0), after the effects. It is saved with the preset and makes presets equally loud without changing how they sound; the balance between tracks is in the final mixer. All factory presets are matched. |
| Envelope (ADSR → amp) | Attack 1 ms–5 s, decay 1 ms–5 s, sustain 0–100%, release 1 ms–10 s. Attack rises on a slightly convex curve and is over exactly when its time is up; decay and release are exponential (analog-style) and 95% done in their time. |
| LFO 1 → pitch | On/off; sine, triangle, square; rate 0.1–20 Hz; depth 0–1200 cents (default 10); free-running, one for all notes of the track |
| LFO 2 → cutoff and volume | On/off; sine, triangle, square; rate 0.1–20 Hz; cutoff depth 0–4 octaves (exponential), applied equally to all active filters; volume depth 0–100% (multiplies amp level) |

### Effects (per track, stereo, in this order, each with on/off)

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
| Track output (display only) | Scope, spectrum and level meter of the selected track, before the final mixer; no controls |
| Final mixer | For each active track: level −inf to +6 dB (default 0; −60 dB and below is silence) and pan L–R (equal power, −3 dB in the middle); mute and solo (while any track in use is soloed, only soloed tracks are heard; mute wins over solo); master level −inf to +6 dB; a mute for everything that comes out, which a recording in the making doesn't notice and which is never saved, so that no music opens in silence; a limiter on the master output that never lets the peak past 0.98 and leaves everything below it untouched (with a "limiting" light) |
| Recorder: full mix | Record and play back. Always a WAV file: everything is baked in, the click is left out. Play, stop, back to the start, and a click on the picture to go somewhere. It can be edited (Sound editor, above). Playing a recording stops the transport, and starting to record stops playback. A recording made at another sample rate is converted. |
| Recorder: each track | A track's Rec records into any of: its loop (default), a MIDI file, a WAV file. The WAV is the track's finished sound before the mixer, so level, pan, mute and solo don't matter. The MIDI file holds the notes that were heard, including those of the sequencer, the loop and the arpeggiator, with pitch bend, mod wheel and tempo. Without the loop, Rec leaves the transport alone. A MIDI file can be loaded into any track's loop (up to 64 bars and 2048 notes), which plays it with that track's sound. |
| Recorder: the song | Plays the song from bar 1, once, and records the full mix. It ends by itself when the output has been silent for 0.3 s after the last bar, or after 20 s. |
| Recording format | For the mix and for each track on its own: 16-bit, 24-bit (default) or 32-bit float, and a folder (default `$XDG_MUSIC_DIR/Synthia` or `~/Music/Synthia`; on Windows, `Synthia` in the Music folder). The sample rate is the engine's. Names start with the time, such as `2026-12-24T081500-track-2-Pluck.wav`; no file is ever written over. |
| Audio engine | Sample rate 44.1 or 48 kHz; buffer 64–1024 samples; shows latency (buffer ÷ rate); parallel rendering on or off; shows the share of the available time that rendering takes |
| Presets | Each track has its own preset, shown on its track. Loading one changes only the selected track: never another track, the track count, the mixer or the tempo. Any track can be removed, and the ones after it move up. That changes no sound, and the track comes back as it was when a track is added again. Loops, Notes, mute and solo belong to the track and are saved in setups, not in presets. The preset list shows categories on the left and their presets on the right, stays open while sounds are tried, and has a "Your own" group. Also previous/next, Save, Save as (with a name and a category), Rename, change of category, Delete, and Init. Anything a file leaves out gets its default, so no preset depends on the one before. Factory presets are read-only; saving under the same name makes a user preset that takes its place until it is deleted. Save lights up while the track has unsaved changes. Loading another preset keeps them, and More… brings them back. **A preset changes the sound, not what the track plays:** a pattern or arpeggio that the user made stays, and so does any pattern when the new preset has none. Only otherwise does the preset bring its own; More… can load it at any time. "Start from scratch" and setups replace both. |
| Setups | A menu of their own, because they replace all tracks, the mixer and the tempo. Load, Save, Rename and Delete. The tracks from before can be brought back. Files from older versions with more than one track are setups; those with one track are presets. |
| Projects | **New Project**, **Save Project** and **Import Project** are first in the top bar. **Export Track** is on each track, and **Import Track** next to *Add a track*. See [Projects](#projects). |
| Messages | Shown in the top bar for some seconds. One that doesn't fit there floats below it and lets clicks through, so that nothing on the panel moves. |

### Panel

- **Everything scales with the text.** All sizes are in em. The text size (8–32 points, A− and A+, Ctrl with +, − and 0) is multiplied by the display's scale: `$SYNTH_SCALE`, or else the desktop's `Xft.dpi`.
- **It fits any window.** From about 85 em wide the sound section is a diagram with arrows. In a narrower window the cards wrap in signal order. Cards never overlap, and only the page scrolls; the top and bottom bars stay.
- **It is easy to read.** Dark and Light are explicit choices. In both, body text has a contrast of at least 7:1, small text and titles 4.5:1, and curves 3:1 (tested).
- **Signs on buttons:** actions have a sign in front of their word. Only signs that everybody knows stand alone (metronome, settings, help, more, undo, redo, clear, zoom), and those say in a hint what they do. When a button is too narrow for both, the word gives way.
- **Every parameter has a control,** with its value and unit in words. Choices are buttons with names, never knobs. An effect or module that is off is dimmed.
- **Graphs show the real thing.** They use the same functions as the sound: filter and EQ curves, envelope, distortion, compressor. The filter and EQ curves can be dragged.
- **Knobs:** drag up or right, Shift for fine steps, double-click to reset, right-click to type a value. The mouse wheel always scrolls the page and never changes a value.
- **Sequencer steps:** click for on or off, drag up or down for the note, drag sideways to move it to another step (the two trade places; with Ctrl it is copied), right-click to select without changing. There is a row for each note of the track. A further note that is switched on for the first time stacks a major chord on the lowest one. Resting rows are grey and don't react. Clear empties the pattern, resting rows included. Until there is a new one, its button brings the steps back.
- **The computer keyboard and the on-screen piano play the selected track.** A key lets go even if it is released in a text field or another window.
- **Remembered between launches:** text size, theme, window size, open sections, mixer height, folded tracks, audio and MIDI device, each controller's map, sample rate and buffer, and how the mix and each track are recorded.
- **Badges:** a part that exists once per note has "×N" beside its title when the track plays N notes, N > 1. Effects and LFOs never have one.
- **Tracks come first,** in a section that folds. Each track has two rows. The upper one has the track's color, its name and a note. The lower one has the number (click to select), preset, Save Preset, More…, Notes, mute, solo, Export Track, Rec, Loop, length, a picture of the loop and ×. Folded, the header still tells how many tracks there are and which one is shown. *Fold the others* leaves one slim row for each track that isn't selected: color, number, name, mute, solo, Rec, Loop and the picture.
- **A track's name stands in for its preset's** in the mixer, the song, the Tracks header, the sound editor, messages and the names of files. Without one, or with nothing but spaces, the preset's name is used there. Name and note belong to the track: they stay when another preset is loaded, move with the track, and are never part of a preset. A name has at most 60 bytes and a note 300. Pointing at a track in the mixer shows its note.
- **Every track has its own color.** A new, imported or returning track gets the first of 16 colors that no other track has, or one much like it. Those were checked for color-blind people and against both themes. The user can pick any color, also one that is used already, and that choice is kept. A color that would be hard to see on the theme is drawn a little darker or lighter. It is part of the track in the same way as the name. Text never has a track's color, and its number or name is always beside it.
- **The top bar keeps its height while someone plays.** The last note is shown beside the sound card's state only where there is room for it.
- **The mixer stays at the bottom:** an upright fader with a meter, pan, mute and solo per track. If there are more strips than fit, they can be moved sideways, the selected one comes into view, and the master stays. In a low or very narrow window, or when *Tall mixer* is off, it is a row of sliders. The diamond on a strip makes a keyframe at the marker, or takes it away: filled when there is one right there, in color when the fader has others. The recorder for the full mix is beside the faders, or below them when there is no room.
- **Nothing sounds at the start.** The transport stands still until Play, unless a preset was named on the command line.
- **Play in the top bar is the master:** the song in Song mode, or else all loops and sequencers that are on, and the click. **Play on the sequencer card** is for that sequencer and nothing else. If nothing plays yet, it starts alone at step 1, and everything else that is switched on waits for the master. If something plays, it joins in. Its Stop silences only this sequencer and leaves its switch alone; the transport stops only if nothing else plays.
- **Song section:** below the effects, because it is about all tracks and the sections above it are about the selected one. Its buttons are those of a tape machine: to the beginning, back a bar, play or pause, stop, forward a bar, to the end, repeat. Beside them are the bar, the beat and the time.
- **The marker** is a line over all lanes with a head on the ruler. It can be dragged, a click on the ruler puts it there, and a click on its head selects it. Then the arrow keys move it by a beat, with Shift by a bar, and Home and End go to both ends. It stands on bars, and where they are wide enough on beats or sixteenths. While the song plays, a dragged marker counts when the mouse lets go.
- **Blocks:** a click on a free place puts the track's chosen loop there, or its sequencer if the loop is empty and there is a pattern. Drag a block to move it, with Ctrl to copy it, and its right edge to stretch it. Two dots on its upper edge are for its fades. Right-click for another loop, fades, level, filter, pan, repeat, stretch to the next block, and delete. A block that doesn't fit goes back. A click on a block also shows its loop on the track. Blocks show their notes and their fades, and have a color for each loop. The timeline fits the whole song unless it is zoomed.
- **Faders** shows the mixer's faders on the lanes instead of the blocks, which stay visible behind them, and one more lane for the full mix. A click makes a keyframe, a drag moves it, and a right-click or Del deletes it. The upper part of a lane has more room for each decibel, because that is where mixes are made.
- **Mapping mode** outlines everything that can be assigned and marks what is. Nothing on the panel can be changed by accident meanwhile. A track's sound controls are assigned for the selected track unless *Track N only*, or *Track N or N+8* for controllers that switch between banks, is chosen; those on tracks and in the mixer are for their own track.
- **Help mode** (Help, or F1) keeps the panel in view and opens a side panel. A click on anything explains it and changes nothing. The side panel shows the text, the range and default of a setting, the part it belongs to, and a diagram of a track and all that is around it. The part that is explained is lit in the diagram. A click on the diagram explains that part and scrolls the panel to it. Every target has a topic (tested). Sound goes on, and keys still play.
- **Problems are shown in the top bar** in plain words: no sound card, a preset that can't be saved, and so on.

### Visualizer

A section below the song. It answers two questions about the full mix: which frequencies are missing, and which track is where.

- **What it hears:** the full mix as it is recorded, so without the click, or a recording that is being played. Each track is heard after its level, pan and the master. While nothing plays, the last picture stays. After a second of silence, a new sound starts a new average.
- **What can't be heard isn't shown.** Each lane begins with a box, which is the same switch as the track's mute: whichever is clicked, both change. The box of the full mix is the same as the master's mute, and empties the whole picture. A track that is silent because of a solo isn't shown either, but its box stays on. Muted tracks are still followed, so that they are back at once.
- **Waveforms:** the last 10 seconds. The mix is on top, left above the line and right below it, at its true level. Below it is a lane for each track, all at the same scale. A click selects the track.
- **Frequencies:** a bar for each of the 31 bands. Its height is the average power of all tracks that are heard, added up, over about 5 seconds. Its parts show how much of it comes from which track. A line shows the last third of a second. Both sides are measured on their own, so that they can't cancel each other out.
- **The usual level** is a band across the picture. Its shape follows Pestana et al., *Spectral characteristics of popular commercial recordings 1950-2010* (AES 135, 2013): −5 dB per octave from 100 Hz to 4 kHz, which is −2 dB per octave for bands of a third of an octave, steeper above, and a steep end below 60 Hz. The paper has no numbers for both ends, so the steepness there and the width of the band (±9 dB below 60 Hz, ±6 dB, ±8 dB above 5.6 kHz) are our own estimates.
- **It is moved to the loudness of the mix** by the median of the differences of all bands that have sound. So one loud bass doesn't make everything else look like a gap.
- **Ranges:** each says *fine*, *quiet* (softer than the usual level allows), *empty* (another 9 dB softer) or *strong* (louder). A click explains what one hears there, how to fill or tame it, and which tracks sound there.
- **It is a help, not a rule,** and the help text says so.
- **It must not disturb:** the audio thread only copies samples into a queue. The panel looks at one track per frame, and it does nothing while the section is folded.

### Controller maps

A map says what a controller has and what each control does. It is a JSON file, so that people can edit and share it. Device facts are only in these files, never in the code.

- **Which map:** by default, the one with a `ports` entry that is part of the device's port name. An entry that begins with `=` must be the whole name, for systems that give a device's main port no name of its own. The user can choose another one per device, or none. A device without a map gets one when something is first assigned.
- **Files:** `maps/` in the source, installed to `share/synth/maps`, holds the factory maps. The user's are in `~/.local/share/synth/maps` (Windows: section 6b, macOS: section 6c). A change to a factory map is saved there under the same name and takes its place; throwing it away brings the factory map back.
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

`"banks": true` says that the map was made since there are more than eight tracks. The user's own version of a factory map without it is brought up to date when it is read: what still did the same as in the old factory map for one track now does it for that place in both banks, and the switch is added if its button is free.

**Targets.** `voice1` to `voice16` for the tracks, which were called voices when the first maps were made, or `selected` for the selected track, or `slot1` to `slot8` for that place in the bank:

| Id | What |
|---|---|
| `voice1.mixer.level`, `.pan`, `.mute`, `.solo` | The mixer |
| `voice1.loop.record`, `.on`, `.clear`, `.bars`, `.quantize`, `.next` | The loop, and the next one of the eight |
| `song.on`, `.repeat`, `.record`, `.play`, `.stop`, `.start`, `.end`, `.back`, `.forward` | The song and its buttons |
| `song.faders` | Record fader moves |
| `bank.switch` | Switch between tracks 1–8 and 9–16. It does nothing with eight tracks or fewer. Selecting another track on the panel also shows its bank. |
| `voice1.preset.next`, `.previous` | Presets |
| `voice1.steps.1` to `.32` | Sequencer steps, first row |
| `voice1.steps.play` | Play this sequencer alone |
| `voice1.steps.clear` | Clear the steps |
| `voice1.steps.record`, `.rest` | Record keys into the steps, and leave a step silent |
| `voice1.select` | Select it (not with `selected`) |
| `voice1.<group>.<parameter>` | Any parameter, with the names used in preset files, such as `selected.filters.lp.cutoff` or `selected.notes.count` |
| `mix.record`, `mix.play` | Record the full mix, and play the recording |
| `master.level`, `master.mute`, `transport.play`, `transport.tempo`, `transport.click`, `transport.panic`, `voices.add`, `voices.remove` | For all tracks |

---

### Projects

*New Project* stops the transport, and leaves one empty track, the default tempo, all faders at 0 dB and nothing muted. *Close*, in the upper right corner, ends Synthia, and so does the button of the window.

- **Both ask whether to save first, but only if something changed** since the last time that everything was loaded, started new or saved, as a project or as a setup. Playing and selecting tracks is no change. The answers are *Save first*, *Don't save* and *Cancel*, which Escape does too. If saving is cancelled or fails, nothing is cleared or closed.
- **Files are finished first.** While sound files are being written, Synthia stays open until they are done. Closing it once more does without the rest.
- **A new project can be undone** with *Bring back the tracks you had before*, until Synthia ends.
- **When the system ends the program,** as when logging out of Linux, there is no question.

*Save Project* asks for a name and makes a new folder `~/Music/Synthia/Projects/<time>-<name>`. It never writes into an old one.

| File | Contents |
|---|---|
| `project.json` | The music: `{"synthia": "project", "version": 1, "name", "selected", "presets", "setup"}`. `setup` is a setup as in the preset files, with the names of the tracks' presets. `presets` holds the user's own presets that the tracks play. It is all that is needed to open the project, apart from takes. |
| `settings.json` | The program's settings, as in `ui.json` |
| `takes/<id>.wav` | What was recorded from the microphone. `project.json` needs these. |
| `maps/*.json` | The user's own controller maps, and those in use |
| `tracks/<n>-<preset>.json` | One track: `{"synthia": "track", "version": 1, "presets", "track"}`. `track` is a preset with `loop`, `level`, `pan` and `lane` (its blocks in the song) and `fader` (its keyframes). With ten tracks or more, all numbers have two digits. |
| `tracks/<n>-<preset>.mid`, `.wav` | Its notes after the arpeggiator (not for mic tracks), and its sound before the mixer |
| `mix.wav` | The full mix |

*Export Track* writes the three files of one track into `~/Music/Synthia/Tracks/<time>-<preset>`, without asking. *Save Project* has the settings for both: sound files or not, quality, and folder.

Rules:

1. The JSON files and the takes are written first and at once. If one fails, the user is told, and no sound is made.
2. MIDI and WAV files follow in the background, one export after the other, on an engine of their own, faster than real time. The user goes on playing. Closing the program or *Cancel* stops them. A file gets its name when it is complete, so there are never half files.
3. If the song has blocks, it is played once, from bar 1 to its end. If not, everything that is switched on plays for as long as the longest loop or pattern. If nothing is switched on, everything plays. A track that isn't heard in that gets a run of its own with its loop, or else its pattern. A track with neither gets only its JSON file, and the message says so.
4. All files of a run start together and have the same length. After the end they go on until the last echo is gone, for 20 seconds at most.
5. Files are 32-bit float unless the user chooses otherwise, because a track can be louder than 16 or 24 bits can hold before its fader. If that happens, the message names the track.
6. *Import Project* replaces the tracks, the song, the mixer and the tempo, and stops playing. From the settings it takes only what belongs to the music: what each track's Rec records into and how, and the choice of controller maps. The sound card, the MIDI device, folders, window and look stay.
7. Presets and maps that are missing are added. The user's own are never overwritten; a track sounds right in any case, because the project has its whole sound.
8. *Bring back the tracks you had before* undoes an import, settings included.
9. *Import Track* adds a track behind the others, with its preset, notes, pattern, loops, level, pan and place in the song. All 16 in use: the button is off.
10. A project's folder, a file in it, or a track's `.json` can also be dropped on the window.

## 5. Project layout

```
synthia/
  CMakeLists.txt
  guix.scm          # package definition, also the dev environment
  start_guix.scm    # update, build if needed, run
  start_win.bat     # the same for Windows; also gets the tools
  start_macos.command  # the same for macOS
  .guix-channel     # optional, if published as a channel (Phase 7)
  data/             # synth.desktop, icon; for Windows: icon, manifest, version, GCC specs; for macOS: icon, Info.plist
  docs/             # screenshot
  presets/          # factory presets, one track each; setups/ holds the factory setups
  maps/             # factory maps for controllers
  src/
    core/       parameters and their text, shared values, smoothing, files,
                thread priority
    engine/     audio engine, worker pool, final mixer, ring buffer, WAV files
    track/      track, note copies, track manager
    modules/    oscillator, noise, mixer, filters, amp, envelope, LFO
    fx/         effect base, delay line, distortion + bitcrusher, compressor + EQ,
                chorus + flanger + phaser + tremolo, delay + reverb
    notes/      held notes, arpeggiator, sequencer, loop, song, shapes of blocks, keyframes, clock, step rates
    tape/       recorder, WAV and MIDI files
    edit/       edited sounds as lists of pieces, and takes made from them
    control/    controller maps, targets, and the mapper between them
    midi/       input, and output for lights: ALSA, WinMM for Windows, CoreMIDI for macOS
    mic/        the microphone, takes, and what a mic track plays
    presets/    preset files and the preset store
    project/    projects and exported tracks, and rendering them into files
    gui/        layout, theme, analysis, mix picture and prefs (no window needed, so they are tested);
                widgets, cards, tracks, tape panel, song panel, fader lanes, visualizer, sound editor, mapping bar, help and app (drawing)
    standalone/ main, audio output, display scale, synth-render
    plugin/     DPF front end, host parameters
  third_party/  doctest, imgui, inter (license), nlohmann
  tests/
  tools/        make_font.py, release_linux.sh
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

### Phase 1: One track makes sound, with the GUI shell

- CMake project with an `install` target, and a `guix.scm` package definition (section 6a) that builds it. Day-to-day work happens inside `guix shell -D -f guix.scm`.
- Audio engine with an output stream at 48 kHz.
- MIDI input on one channel.
- One Track with oscillator (sine, saw, square), ADSR envelope and amp.
- **GUI shell:** Dear ImGui window (SDL2 + OpenGL 3) with the top bar (engine sample rate, buffer and latency; preset area as a placeholder), the shared MIDI bar, and the track panel with the signal-flow area.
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

### Phase 3: Multiple tracks

- Fixed array of 16 tracks with a track-count setting (1–16, default 2).
- TrackManager with MIDI-channel routing (channel N → track N) and round robin as an option.
- Final mixer with per-track and master levels.
- Mono last-note-wins priority inside each track.
- **GUI:** track-count selector (1–16) in the top bar, one track tab per active track (the track panel shows the selected track's settings), routing choice in the MIDI bar, final mixer bar with level and pan for each track and the master limiter light, per-track output scope, Panic button.
- MIDI expression from section 4: velocity, pitch bend, mod wheel, sustain pedal, all-notes-off. GUI: velocity sensitivity on the Amp card and the velocity-to-cutoff "Vel" knob in the Filters group header.
- Rendering is still single-threaded here; parallel rendering comes in Phase 4, once the effects make it matter.

**Done when:** with the count set to 8, eight different sounds play at once from eight channels; switching tabs shows each track's own settings; changing the count while playing causes no clicks or dropouts.

### Phase 4: Effects

- Effect base class with on/off and bypass.
- **GUI first:** the effects chain in the signal flow and the full-width "Effect controls" section. Then each effect brings its own card and graph.
- Build in this order: distortion (shaping curve), EQ (frequency curve with band handles), delay (echo taps), reverb (decay tail), compressor (transfer curve), chorus, flanger, phaser (modulation waves), tremolo (volume pulse), bitcrusher (stepped wave).
- Profile after each one with `perf`; keep a per-module CPU budget.
- **Parallel track rendering** (section 3): worker pool, atomic work claiming, serial fallback.
- **GUI:** a switch for spreading tracks over several cores, and the engine's CPU load in the top bar.

**Done when:** all ten work per track, each with its card and graph; on the ThinkPad X1 (on battery too), 8 tracks running all effects at a 256-sample buffer play for 10 minutes without dropouts; and parallel output matches serial output sample for sample. If that fails, optimize the slowest effect (often reverb), or share delay and reverb after the final mixer, and note the decision.

### Phase 5: Note sources

- Arpeggiator per track.
- 32-step sequencer per track with per-step note, velocity and gate.
- Shared tempo clock that both use, and the note-source merging from section 4 (keyboard + sequencer → held notes → arp or mono logic), with Retrigger/Legato and glide.
- **Panels:** arpeggiator card (patterns, rate, octaves, gate, swing, hold) and sequencer card in the track panel. Every sequencer setting is a real control: on/off, play/stop, BPM, length, rate, direction, swing, pattern copy, paste and clear, plus the step grid with note names and the step editor (on, note, velocity, gate). Trigger mode and glide sit with the envelope.

**Done when:** the arp and sequencer stay in time with each other for several minutes, steps can be edited while playing, and switching patterns doesn't drop notes.

### Phase 6: Presets

- JSON save and load (`nlohmann/json`) for the track count, every track and the final mixer.
- Presets per track, setups, and the preset list with categories (section 4).
- 181 factory presets besides Init, 12 of them for the microphone, and 22 setups: grooves, stacks and chords.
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
- **MIDI:** take notes from the host; MIDI-channel routing to tracks works as in the standalone app.
- **Parameters:** expose a **curated, fixed** set to the host, never every setting:
  - For **all 16 tracks, always** (so the list never changes with the track count; 9 to 16 come last, behind the master, so that nothing moved when they were added): mixer levels, filter on/off, cutoff and resonance, amp gain, envelope ADSR, LFO rates and depths, each effect's on/off and mix, and the main knobs listed for each effect in section 4. Final mixer levels, pans and master.
  - **Not exposed** (kept in the plugin state only): sequencer steps and patterns, arp patterns, routing, track count, waveform and mode choices, preset name.
  - Roughly 80 parameters per track, 633 in total. Parameters use stable IDs of the form `v{voice}.{module}.{param}` (e.g. `v3.lp.cutoff`), hashed to a fixed number for formats that need integers; the mapping is frozen once released.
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

## 6b. Windows

Synthia for Windows is **one portable folder**, like Blender's zip file: no installer, nothing in the registry, and it runs from anywhere.

```
Synthia-Windows/
  Synthia.exe       # needs only what Windows itself has
  presets/ maps/    # the factory ones; replaced by every update
  portable/         # settings, and the user's presets, setups and maps; never touched by an update
  LICENSE.txt
  licenses/         # of the libraries that are built in
```

- **`portable`:** while this folder is beside the program, everything the user makes that isn't a recording or a project goes there. Without it, `%APPDATA%\Synthia` is used. Recordings and projects go to `Synthia` in the Music folder either way.
- **`start_win.bat`** does everything from a double-click: get the source or update it, get the tools, build what has changed, put the folder together, start the program. It works alone in an empty folder, offline once it has run, and in folders with spaces in their names.
- **Tools** are downloaded once into `.win` beside the script: GCC with CMake and Ninja (WinLibs), SDL2, and MinGit if there is no Git. Versions are fixed, and a file whose SHA-256 is wrong is never used.
- **An update can't leave the user without a working program.** The new one takes the old one's place only after it was built. If the build fails, the script offers the last version. While Synthia is open, nothing is replaced.
- **Everything is linked in** (`-static`), so there are no DLL files to lose. The manifest sets UTF-8, so names in any language work, and sharp text on every screen.
- **File names:** Windows forbids more names than Linux does. The program says so when a preset gets such a name.

---

## 6c. macOS

Synthia for macOS is **one app**, `Synthia.app`, which can be dragged anywhere. Like Blender there, it keeps the user's files outside.

- **Inside the app:** the program, SDL2 as a framework, the factory presets and maps, and the licenses of the libraries that are built in. It needs nothing else, and never writes into itself, because that would break its signature.
- **The user's files:** settings, presets, setups and maps are in `~/Library/Application Support/Synthia`. Recordings and projects go to `~/Music/Synthia`.
- **`start_macos.command`** does what `start_win.bat` does, with the same promises. The compiler is Apple's (Xcode or its command line tools); CMake and SDL2 are downloaded once into `.mac`. It must work with bash 3.2, the one that macOS has.
- **Oldest system:** macOS 11. The app is built for the kind of Mac that builds it, Intel or Apple.
- **Signature:** the app is signed without a name, so no account at Apple is needed. macOS takes each new version for a new program, and asks for the microphone again.
- **Screen:** sizes are in macOS' units, and letters are drawn with the full number of pixels on Retina screens.
- **Keys:** `Cmd` takes the place of `Ctrl`, also in the texts.

---

## 7. Testing

- **Unit tests** (doctest) for each module, using the ranges and defaults in section 4: a known input gives the expected output (e.g. low-pass at 1 kHz attenuates 10 kHz by the expected amount; envelope reaches sustain at the right time).
- **Render tests:** an offline command renders a short note to a WAV file for listening and comparison, with no sound card needed.
- **Real-time safety checks:** run under a debug build that traps allocation on the audio thread (a custom `operator new` hook), plus AddressSanitizer and ThreadSanitizer builds in CI.
- **Performance test:** time one block for each module, for a full track, and for 1, 2, 4, 8 and 16 tracks serial and parallel; log the CPU budget used, on both the desktop and the laptop.
- **Note logic tests:** merging keyboard and sequencer notes, arp over held notes, last-note priority, Retrigger vs Legato, sustain pedal, all-notes-off.
- **Gain staging:** a full-scale saw with every filter on, maximum resonance and all effects at full mix never exceeds 0 dBFS after the limiter.
- **Parallel correctness:** render the same MIDI serially and in parallel and compare the outputs; ThreadSanitizer build covers the worker pool.
- **Windows and macOS:** `synth_tests` builds there as well. The one for Windows can run in Wine.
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
