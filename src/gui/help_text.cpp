// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/help_text.h"

#include "control/track_id.h"
#include "gui/keys.h"

#include <algorithm>
#include <array>

namespace synth {
namespace {

constexpr auto kTopics = std::to_array<HelpTopic>({
    {"overview", "How Synthia works",
     "Click anything on the panel or in the picture to read about it. Nothing changes while the help is open.\n\n"
     "The picture shows one track from top to bottom. Keys, the sequencer or a loop say which notes to play. Each note is made by "
     "an oscillator, shaped by filters and an envelope, and then all notes go through the effects together. Parts marked with a number such as ×3 are there once for each note. The mixer puts the "
     "tracks together, and what comes out can be recorded.\n\n"
     "You can have up to 16 tracks, each with its own sound and eight loops. The Song timeline says which track plays which loop, and when."},

    // --- Tracks ---
    {"track", "Track",
     "One instrument: a sound, a sequencer, an arpeggiator and a loop of its own. The panel below shows the track whose number is lit."},
    {"track.name", "Track name",
     "What you call this track, like “Verse bass”. The mixer, the song and the names of exported files use it. Without one, the track goes by its preset.\n\n"
     "The name is saved with setups, projects and exported tracks. It stays when you choose another preset."},
    {"track.note", "Track note",
     "A note to yourself: what the track is for, or what is still to do. It is saved like the name. Point at the track in the mixer to read it there too."},
    {"track.color", "Track color",
     "Shows which track is which, in the mixer, the song and the visualizer. Every track gets a color that no other one has. Click it to choose any color you like. It is saved like the name."},
    {"select", "Track number", "Click it to show this track below and to play it from your keyboard. The strip at its foot shows how loud it is."},
    {"preset", "Preset",
     "The sound of this track. The arrows step through the list, and the name opens it. A preset changes only the sound: your pattern, "
     "your loop and the number of notes stay.\n\nSave Preset stores the sound as a preset, with its pattern. More… has Save as, rename, delete and a way back."},
    {"notes.count", "Notes",
     "How many notes this track can play at once.\n\nWith 1 it plays one note, like a bass or a lead, and overlapping notes can glide. "
     "With 2 to 8 it plays chords. Each note then gets its own copy of everything marked “×”: noise, oscillator, mixer, filters, "
     "envelope and amp. The copies share their settings.\n\nThe sequencer gets a row for each note. If you choose fewer, the "
     "spare rows turn grey and silent but keep what is in them.\n\nWhen all notes are taken, a new one replaces one that is fading, or else the oldest."},
    {"mixer.mute", "Mute (M)", "Silences the track. It plays on unheard, so it stays in time."},
    {"mixer.solo", "Solo (S)", "While any track has this on, you hear only the tracks that do."},
    {"loop.record", "Rec", "Records what you play on this track into whatever is chosen next to it: the loop, a MIDI file, a WAV file, or several of them."},
    {"record.into", "What Rec records",
     "The loop keeps your notes and repeats them. A MIDI file keeps the notes, so you can give them another sound later. A WAV file keeps the finished sound "
     "of this track. You can choose several. Quality and folder are here too."},
    {"loop", "Loop",
     "Notes you played, repeated round after round. Press Rec and play; from the next round on you hear it, and every further round adds to it. "
     "Since it keeps notes and not sound, you can change the preset afterwards."},
    {"loop.on", "Loop on or off", "Plays this track's loop along with everything else, or stops it. The notes stay."},
    {"loop.bars", "Loop length", "From one bar to 64. Here you also choose whether recorded notes are moved to the nearest beat, or keep your timing."},
    {"loop.picture", "Picture of the loop", "Each bar is a note: higher is a higher note, longer is a longer one. The line shows where the loop is now."},
    {"loop.slot", "Which loop (A to H)",
     "Each track keeps eight loops side by side, for example A for the verse and B for the chorus. Everything about the loop, from Rec to Clear, is about the one that is chosen here. "
     "A copy makes a good start for a variation.\n\nThe Song timeline puts them in order."},
    {"loop.next", "Next loop", "Goes on to the track's next loop, A to H."},
    {"loop.clear", "Clear", "Erases the notes in this loop."},

    // --- Microphone ---
    {"mic", "Microphone",
     "A mic track takes its sound from a microphone and not from an oscillator: your voice, a guitar, anything. Add one with “+ Add a mic track”. It has filters, effects, a fader and a lane in the song like every other track.\n\n"
     "Press Rec and sing. If nothing plays yet, four clicks count you in. The recording lasts for one round of the loop, so choose its length first. Then it stops by itself and plays along.\n\n"
     "Wear headphones, or the microphone hears the music too. It is off while there is no mic track."},
    {"mic.level", "Microphone level",
     "How loud your voice arrives. It should be well visible and never turn red. Turn it up or down on your audio interface, or with Gain in the Amp.\n\nClick it to choose another microphone or to measure its delay."},
    {"mic.hear", "Hear me",
     "Lets you hear yourself through the track, with its effects, while you sing. Use headphones: with speakers the sound goes round in circles and howls. Panic switches it off. It is always off when a project is opened."},
    {"mic.take", "Take",
     "One recording of your voice. Each loop, A to H, has room for one. The recording itself is dry, so you can change the effects afterwards.\n\n"
     "Recording again replaces what you sing over, and only that. The letter next to it brings back the take before, and Clear can be undone.\n\n"
     "A take keeps its speed. If you change the tempo afterwards, it no longer fits, and the picture says at which tempo it was sung."},
    {"edit", "Sound editor",
     "Changes a recording: a take of a mic track, or a recording of the full mix. Open it with Edit next to the picture, or double-click the picture. For a take on the timeline, right-click its block.\n\n"
     "The original is never changed, and Undo goes back all the way. A take plays with your edits at once. An edited mix is saved as a new recording: with the button, or by itself when you go on to something else."},
    {"edit.picture", "Picture of the sound",
     "Drag across it to choose a part. Drag one end of the part to change it. A click sets the line where Paste and the fades work and where playing begins, and a double-click chooses everything.\n\n"
     "The mouse wheel looks closer, and with Shift it moves sideways. Red places are too loud."},
    {"edit.tools", "Editing",
     "These work on the part you chose. Keep, Cut, Silence and Copy need one. The others work on the whole recording if nothing is chosen.\n\n"
     "A take always stays as long as its loop. Cut moves the rest up and leaves silence at the end. Silence leaves everything in its place. Earlier and Later move the whole take, if you sang a little late or early."},
    {"mic.delay", "Delay",
     "What you hear left the computer a moment ago, and your voice takes a moment to get in. Recordings are moved back by that much, so that they are in time.\n\n"
     "Measure plays five clicks and listens for them. Do it once for your equipment, with speakers, or with the microphone at your headphones."},

    // --- Song ---
    {"song", "Song",
     "A timeline from left to right, with a lane for each track. A block says which loop the track plays there, and for how long. Use the same loop in many places: when you change it, it changes everywhere."
     "\n\nWhile the song is on, a track plays only what lies on its lane. Your keys always play."},
    {"song.on", "Song mode", "On: tracks follow the timeline, and everything stops at the end. Off: loops and sequencers play by their own switches. The song's Play button switches it on. Playing a single loop or sequencer switches it off."},
    {"song.play", "Play or pause", "Plays the song from the marker. Pressed again, it pauses, and goes on from the same place later. Play in the top bar and the space bar also play the song while Song mode is on, but they always begin where the marker was put."},
    {"song.stop", "Stop", "Stops, and the marker goes back to where it was. Pressed once more, it goes to bar 1."},
    {"song.start", "To the beginning", "Puts the marker at bar 1. If the song plays, it goes on from there."},
    {"song.back", "Back a bar", "Puts the marker on the bar line before it."},
    {"song.forward", "Forward a bar", "Puts the marker on the next bar line."},
    {"song.end", "To the end", "Puts the marker behind the last block."},
    {"song.lane", "Lane",
     "What one track plays over the song. Click on a free place to put the track's loop there. If the loop is empty and the sequencer has a pattern, the sequencer is put there instead.\n\n"
     "If you record a loop while the song plays, a block with it appears where you played."},
    {"song.block", "Block",
     "The letter says which loop it plays; Seq is the sequencer. It begins at the start of the loop and repeats it as often as it fits.\n\nDrag it to move it, with " SYNTH_CTRL " to copy it. Drag its right edge to make it longer "
     "or shorter. Right-click for another loop, to repeat it, for its level, filter and pan, or to delete it. A click also shows its loop on the track, so that you can change it."},
    {"song.fade", "Fade in, fade out",
     "The two dots on the upper edge of a block. Drag the left one to the right, and the block starts softly and comes up. Drag the right one to the left, and it gets softer up to its end.\n\n"
     "A right-click on the block has more that can change while it plays: its level; a filter that goes from dark over open to thin, for example to open up towards a chorus; and its place between left and right. "
     "All of it happens before the track's effects, so echoes ring on after a fade."},
    {"song.ruler", "Marker and bar numbers", "The marker is the line with the pointed head. It shows where the song is, and where Play begins. Drag it, or click a bar number to put it there.\n\nClick its head to select it. Then the arrow keys move it by a beat, with Shift by a bar; Home and End go to the beginning and the end."},
    {"song.faders.lane", "Faders on the timeline",
     "The button Faders shows the faders of the mixer on the timeline instead of the blocks. A keyframe, drawn as a diamond, says where a fader stands at one place in the song. Between two keyframes, the fader moves by itself.\n\n"
     "Click on a lane to make a keyframe, drag it to move it, and right-click to delete it. The lane at the bottom is for the full mix, for example to fade out the whole song. Keyframes count while Song mode is on."},
    {"song.faders", "Record fader moves",
     "While this is on, play the song and move the faders of the mixer, with the mouse or on your controller. Keyframes remember the moves, and the next time the faders move by themselves. A fader that you don't touch keeps its keyframes. "
     "While the song stands still, a fader that you move gets a keyframe at the marker."},
    {"song.repeat", "Repeat", "On: at its end, the song starts over. Off: it stops."},
    {"song.record", "Record the song", "Plays the song from bar 1, records it into a WAV file, and stops by itself when the last echo is gone."},
    {"song.zoom", "Zoom", "Shows more or fewer bars. Fit always shows the whole song."},
    {"song.clear", "Clear the song", "Takes all blocks off the timeline, or all keyframes off the faders. The loops stay."},
    {"tracks.fold", "Fold the others", "Shows only the selected track in full. The others get one slim row each, so that many tracks fit on the screen. Click a name or number to open another one."},
    {"voices.remove", "Remove the track (×)", "Takes this track away. The others stay as they are. “Add a track” brings it back with its sound."},
    {"voices.add.mic", "Add a mic track", "Adds a track that records from your microphone. The others stay as they are."},
    {"voices.add", "Add a track", "Adds a track, up to 16. The others stay as they are."},

    // --- Notes ---
    {"arp", "Arpeggiator",
     "Takes the notes that are held and plays them one after the other. They can come from your keys, from the loop or from the sequencer, so a "
     "chord in one step becomes a run of notes. It has no rows of its own, because it stores no notes."},
    {"arp.on", "Arpeggiator on or off", "Off: held notes sound as they are played."},
    {"arp.pattern", "Order", "Up starts at the lowest note, Down at the highest, Up-down goes back and forth, Random picks any, and As played keeps the order in which you pressed the keys."},
    {"arp.rate", "Rate", "How fast the notes follow each other, as a part of a bar. T is for triplets: three in the time of two."},
    {"arp.octaves", "Octaves", "Repeats the notes higher up, over as many octaves."},
    {"arp.gate", "Gate", "How long each note lasts. Low is short and plucked. At 100% each note runs into the next."},
    {"arp.swing", "Swing", "Delays every second note, for a shuffling rhythm."},
    {"arp.hold", "Hold", "Keeps the last chord going after you let go of the keys."},
    {"arp.chord", "Chord", "Builds a chord on every note that comes in. With it, one key, or one note in a step, is enough for an arpeggio."},
    {"seq", "Sequencer",
     "A pattern that plays itself. Each column is a step, played from left to right. Each row is one note of the track, so a step with three rows lit is a chord of three notes.\n\n"
     "Click a step to switch it on or off. Drag it up or down to change the note, and sideways to move it."},
    {"seq.on", "Sequencer on or off", "Whether the pattern plays when everything is playing."},
    {"seq.play", "Play", "Plays or stops only this track's sequencer, whatever else is switched on. The Play at the top is for all tracks together."},
    {"steps.record", "Record steps",
     "Fills the steps from your keyboard. While it plays, what you press goes to the nearest step. While it is stopped, each key or chord fills one step and moves on to the next."},
    {"steps.rest", "Rest", "Leaves the marked step silent and goes on to the next, while you record step by step."},
    {"steps", "Step",
     "One place in the pattern. Click: on or off. Drag up or down: change the note. Drag sideways: move it, or copy it with " SYNTH_CTRL ". Right-click: select it without changing it.\n\n"
     "The first note you add in a further row goes with the chord below it. The strip shows how long the note lasts.\n\n"
     "Grey rows are kept but silent, because the track plays fewer notes. Raise Notes to hear them."},
    {"step.editor", "The selected step", "The exact values of the step you clicked last: its note, how hard it is played, and its gate, which is how long it lasts. A gate of 100% ties it to the next step."},
    {"seq.length", "Length", "How many steps the pattern has before it starts over, up to 32."},
    {"seq.rate", "Rate", "How long one step lasts, as a part of a bar. T is for triplets."},
    {"seq.direction", "Order", "The order in which the steps play: forward, backward, back and forth, or at random."},
    {"seq.swing", "Swing", "Delays every second step, for a shuffling rhythm."},
    {"seq.pattern", "Pattern…", "Copies this pattern to another track."},
    {"steps.clear", "Clear", "Takes all notes out of the pattern, also those in grey rows. Until you put in a new one, the button turns into Undo clear and brings them back."},

    // --- Sound ---
    {"osc", "Oscillator", "Where the tone comes from: a wave that repeats at the pitch of the note. There is one for each note that the track plays."},
    {"osc.osc.wave", "Wave", "Sine is pure and round. Saw is bright and full, good for strings, brass and basses. Square is hollow, like a clarinet or an old video game."},
    {"osc.osc.octave", "Octave", "Moves the track up or down by whole octaves."},
    {"osc.osc.fine", "Fine", "Moves the pitch by a little. 100 cents are one key. A few cents between two tracks make them sound thick together."},
    {"noise", "Noise", "Hiss, without a pitch. Use it for wind, breath and drums, or a little of it to roughen a tone. Its amount is set in the Mixer."},
    {"noise.noise.on", "Noise on or off", "Its level is set in the Mixer."},
    {"noise.noise.color", "Color", "White is bright like a hiss, Pink is softer like rain, and Brown is deep like a waterfall."},
    {"mix", "Mixer (oscillator and noise)", "How much of the oscillator and how much of the noise goes on to the filters."},
    {"mix.mix.osc", "Osc", "Level of the oscillator."},
    {"mix.mix.noise", "Noise", "Level of the noise. Switch the noise on first."},
    {"filters", "Filters",
     "They take parts of the sound away, which is most of what makes a synthesizer sound the way it does. The three work side by side, and what they let through is added up."},
    {"filters.filt.vel", "Velocity", "Opens the filters further when you play harder, so that louder notes are brighter too."},
    {"filters.lp", "Low-pass filter", "Lets the low part through and takes away what is above the cutoff. It makes a sound darker and softer."},
    {"filters.hp", "High-pass filter", "Lets the high part through and takes away what is below the cutoff. It makes a sound thinner."},
    {"filters.bp", "Band-pass filter", "Lets through only what is near the cutoff, like a voice on the phone."},
    {"filters.lp.cutoff", "Cutoff", "Where the filter begins to take away. Turn it down for a darker sound. You can also drag the dot in the picture."},
    {"filters.lp.res", "Resonance", "Brings out what is right at the cutoff. A little gives it an edge, and a lot makes it whistle."},
    {"filters.hp.cutoff", "Cutoff", "Everything below this is taken away. Turn it up for a thinner sound."},
    {"filters.hp.res", "Resonance", "Brings out what is right at the cutoff."},
    {"filters.bp.cutoff", "Cutoff", "The middle of what is let through."},
    {"filters.bp.res", "Resonance", "Higher lets through less around the middle, so it sounds narrower."},
    {"env", "Envelope", "How a note rises and fades. It drives the Amp. Each note has its own, so one note of a chord can fade while the others go on."},
    {"env.env.attack", "Attack", "How long a note takes to reach full level. Short for a pluck or a drum, long to swell like strings."},
    {"env.env.decay", "Decay", "How long it takes to fall from full level to the sustain level."},
    {"env.env.sustain", "Sustain", "The level it keeps while the key is held. At 0% the note dies away by itself."},
    {"env.env.release", "Release", "How long it fades after you let go. Long releases overlap, which uses up notes faster."},
    {"notes.trigger", "Retrigger or Legato",
     "What happens when a note begins while another one sounds. Retrigger starts every note anew. Legato lets it slide over from the last one, and makes Glide work."},
    {"notes.glide", "Glide", "How long the pitch takes to slide from one note to the next. It needs Legato, and notes that overlap."},
    {"notes.bend", "Pitch bend", "How far the pitch wheel of your keyboard bends the notes, in keys."},
    {"amp", "Amp", "Sets how loud each note is, following the envelope and how hard you play."},
    {"amp.amp.gain", "Gain", "The level that goes into the effects. More of it drives the distortion and the compressor harder."},
    {"amp.amp.velsens", "Velocity", "How much louder a note gets when you play harder. At 0% all notes are equally loud."},
    {"lfo1", "LFO 1: pitch", "A slow wave that moves the pitch up and down: vibrato. All notes of the track share it, so they move together."},
    {"lfo2", "LFO 2: cutoff and volume", "A slow wave that moves the filters, for a wah or a wobble, and the volume, for a pulse. All notes of the track share it."},
    {"lfo1.lfo.on", "LFO 1 on or off", "Vibrato on or off."},
    {"lfo1.lfo.wave", "Wave", "Sine and Tri move smoothly. Square jumps between two pitches, like a siren or a trill."},
    {"lfo1.lfo.rate", "Rate", "How many times a second it goes up and down."},
    {"lfo1.lfo.depth", "Depth", "How far it bends the pitch. 100 cents are one key. About 10 is a natural vibrato."},
    {"lfo2.lfo.on", "LFO 2 on or off", "Switches the movement of the filters and the volume."},
    {"lfo2.lfo.wave", "Wave", "Sine and Tri move smoothly. Square switches between two states."},
    {"lfo2.lfo.rate", "Rate", "How many times a second it goes up and down."},
    {"lfo2.lfo.depth", "Cutoff", "How far it moves the filters' cutoff, in octaves."},
    {"lfo2.lfo.vol", "Volume", "How far it turns the volume down and up again."},
    {"chain", "Effects, top to bottom",
     "The ten effects of this track in the order in which the sound goes through them. Switch them here, or click a name for its controls. They are there once per track, so all notes share them."},
    {"out", "Track output", "What the track sounds like after its effects. The upper picture shows the wave. The lower one shows how much there is of each pitch, low on the left and high on the right."},
    {"out.out.level", "Level", "Evens out how loud this sound is. It is part of the preset. To balance tracks against each other, use the mixer at the bottom."},

    // --- Effects ---
    {"dist", "Distortion", "Overdrives the sound, from warm to harsh. A chord gets rough quickly, because all its notes are driven together."},
    {"dist.dist.mode", "Mode", "Soft is warm like a tube amp, Hard clips sharply, and Fuzz is the wildest."},
    {"dist.dist.drive", "Drive", "How hard it is driven."},
    {"dist.dist.tone", "Tone", "Turns the harsh top down."},
    {"dist.dist.mix", "Mix", "How much of the effect you hear. At 0% the sound stays as it was."},
    {"crush", "Bitcrusher", "Makes the sound coarse, like an early sampler or game console."},
    {"crush.crush.rate", "Rate", "Lower is grittier, with a metallic ring."},
    {"crush.crush.bits", "Bits", "Fewer bits are rougher and noisier."},
    {"crush.crush.mix", "Mix", "How much of the effect you hear."},
    {"comp", "Compressor", "Turns loud parts down, so that the sound is more even. With Makeup it gets louder and denser."},
    {"comp.comp.th", "Threshold", "It works on everything that is louder than this."},
    {"comp.comp.ratio", "Ratio", "How strongly it turns down. At 4:1, what is 4 dB too loud comes out 1 dB too loud."},
    {"comp.comp.atk", "Attack", "How quickly it reacts. Slower lets the start of each note punch through."},
    {"comp.comp.rel", "Release", "How quickly it lets go again."},
    {"comp.comp.knee", "Knee", "Higher makes it begin gently around the threshold instead of all at once."},
    {"comp.comp.makeup", "Makeup", "Turns everything up again afterwards."},
    {"eq", "EQ", "Turns the low, middle and high parts of the sound up or down. You can drag the dots in the picture."},
    {"eq.eq.lof", "Low freq", "Everything below this follows Low gain."},
    {"eq.eq.log", "Low gain", "Turns the low part up or down."},
    {"eq.eq.midf", "Mid freq", "The middle of the part that Mid gain works on."},
    {"eq.eq.midg", "Mid gain", "Turns the middle part up or down."},
    {"eq.eq.midq", "Mid Q", "How narrow the middle part is. Higher is narrower."},
    {"eq.eq.hif", "High freq", "Everything above this follows High gain."},
    {"eq.eq.hig", "High gain", "Turns the high part up or down."},
    {"chorus", "Chorus", "Adds copies that drift slightly in pitch, so one instrument sounds like several. It also makes the sound wide."},
    {"chorus.ch.rate", "Rate", "How fast the copies drift."},
    {"chorus.ch.depth", "Depth", "How far they drift."},
    {"chorus.ch.mix", "Mix", "How much of the copies you hear."},
    {"flanger", "Flanger", "A sweeping, hollow sound, like a jet passing by."},
    {"flanger.fl.rate", "Rate", "How fast it sweeps."},
    {"flanger.fl.depth", "Depth", "How far it sweeps."},
    {"flanger.fl.fb", "Feedback", "How strong and metallic it is. Below zero it sounds hollow in another way."},
    {"flanger.fl.mix", "Mix", "How much of the effect you hear. Around 50% is strongest."},
    {"phaser", "Phaser", "A soft, swirling sweep. Well known from electric pianos and guitars."},
    {"phaser.ph.st", "Stages", "More stages give a richer swirl."},
    {"phaser.ph.rate", "Rate", "How fast it swirls."},
    {"phaser.ph.depth", "Depth", "How far it sweeps."},
    {"phaser.ph.fb", "Feedback", "How pronounced it is."},
    {"phaser.ph.mix", "Mix", "How much of the effect you hear. Around 50% is strongest."},
    {"tremolo", "Tremolo", "Turns the volume up and down in a steady pulse. With the Square shape it chops the sound."},
    {"tremolo.tr.shape", "Shape", "Sine pulses gently. Square switches on and off."},
    {"tremolo.tr.rate", "Rate", "How fast it pulses while Sync is Free."},
    {"tremolo.tr.depth", "Depth", "How far the volume drops."},
    {"tremolo.tr.sync", "Sync", "Lets it pulse in time with the tempo. T is for triplets, and a dot makes it half as long again."},
    {"delay", "Delay", "Echoes that fade away."},
    {"delay.dl.time", "Time", "The time between two echoes while Sync is Free."},
    {"delay.dl.fb", "Feedback", "How many echoes there are. Near the top they go on for a very long time."},
    {"delay.dl.tone", "Tone", "Lower makes each echo darker than the one before."},
    {"delay.dl.ping", "Echoes", "Straight keeps them where the sound is. Ping-pong throws them from left to right."},
    {"delay.dl.mix", "Mix", "How loud the echoes are."},
    {"delay.dl.sync", "Sync", "Puts the echoes in time with the tempo. T is for triplets, and a dot makes it half as long again."},
    {"reverb", "Reverb", "Puts the sound into a room."},
    {"reverb.rv.type", "Type", "Room is small and near, Hall is large and smooth, and Plate is bright and dense."},
    {"reverb.rv.size", "Size", "How large the room is."},
    {"reverb.rv.decay", "Decay", "How long it rings on."},
    {"reverb.rv.damp", "Damp", "Higher makes the ringing darker, as in a room with carpets and curtains."},
    {"reverb.rv.pre", "Pre-delay", "The pause before the room answers. A little keeps the sound itself clear."},
    {"reverb.rv.mix", "Mix", "How much of the room you hear."},

    // --- All tracks ---
    {"mixer", "Mixer (all tracks)", "One strip for each track. Here you balance the tracks against each other."},
    {"mixer.level", "Fader", "How loud this track is in the mix. The bar beside it shows its level now. Double-click for 0 dB."},
    {"mixer.key", "Keyframe (diamond)", "Remembers where the fader stands at the marker on the Song timeline. Put the marker somewhere else, move the fader and click the diamond again: in between, the fader moves by itself.\n\nFilled: there is a keyframe right at the marker, and a click takes it away. In color: this fader has keyframes elsewhere. To see and move them all, press Faders in the Song section."},
    {"mixer.pan", "Pan", "Where the track sits between left and right."},
    {"master", "Master", "The level of everything together. After it, a limiter keeps the sum from clipping."},
    {"master.level", "Master fader", "The level of everything together."},
    {"master.mute", "Mute everything (M)", "Silences all that you hear, also the click and a recording that is played. A recording that you are making still gets the full mix. It is off again when you start Synthia."},
    {"limit", "Limit", "Lights up while the limiter turns the mix down so that it doesn't clip. If it is lit all the time, turn the tracks down a little."},
    {"mix.tape", "Full mix recorder", "Records everything you hear into one WAV file, with all sounds and effects baked in, and plays it back. The click is left out."},
    {"mix.record", "Record the mix", "Starts or stops a recording of everything you hear."},
    {"mix.play", "Play the recording", "Plays the recording that is chosen below. Loops and sequencers stop while it plays."},
    {"mix.files", "Files and quality", "Earlier recordings, rename and delete, and the quality and folder for new ones."},
    {"visual", "Visualizer",
     "Shows the full mix: how loud it was in the last seconds, and which frequencies it covers. Use it to find out which part of your music is too full, and where nothing is.\n\n"
     "It listens all the time, also to a recording of the mix that you play. When the music stops, the picture stays. The grey band shows what finished songs usually have. "
     "It is a help, not a rule: a quiet piece for piano has every right to leave the deep bass empty."},
    {"visual.wave", "Waveforms",
     "The last ten seconds. The full mix is on top: left above the line, right below it. Below it is what each track puts into the mix, after its fader. All tracks have the same scale, so you see which one is loud, and where all of them play at once or pause."},
    {"visual.switch", "What is on",
     "The box in front of a track mutes it, so that you neither hear nor see it. It is the same switch as its M: click one, and the other one follows. "
     "Try what your music is without a track, and watch which gap it leaves.\n\n"
     "The box of the full mix does that for everything at once. A recording that you are making isn't touched by it."},
    {"visual.spectrum", "Frequencies",
     "Low sounds are on the left, high ones on the right. The height of a bar is how loud these frequencies were on average, over about the last five seconds. Its colors tell which tracks they come from.\n\n"
     "The grey band is the usual level in finished songs, moved to the loudness of yours. Stripes mark a gap: there is much less than usual. The line shows this very moment. Rest the mouse on a bar to read more.\n\n"
     "Two tracks with tall parts in the same bar get into each other's way. Let one of them have the place, with a filter or the EQ of the other."},
    {"visual.ranges", "Ranges",
     "The parts of what we can hear, as musicians call them. Below each name stands how your mix compares: fine, quiet, empty or strong. Click one to read what you hear there, what to do about it, and which tracks play there."},
    {"piano", "Piano",
     "Click a key to play the selected track. Further down the key is louder. The letters show which keys of your computer keyboard play it. Lit keys are the notes that sound now.\n\n+ and − move the letters by an octave."},

    // --- Top bar ---
    {"project", "Projects",
     "A project is a folder with one piece of music in it: everything that Synthia needs to go on with it, and MIDI and WAV files for other programs. Save Project makes one, and Import Project opens it."},
    {"project.new", "New Project",
     "Starts again with one empty track, without loops or a song, and with all faders at their normal level. If you have changes that aren't saved, Synthia asks whether to save them first. "
     "“Bring back the tracks you had before” in Setups undoes it, until you close Synthia. Your presets, setups and saved projects stay as they are.\n\n"
     "Close, in the upper right corner, asks the same question before Synthia ends."},
    {"project.save", "Save Project",
     "Puts everything into one new folder, named after the time and your song. The file project.json brings it all back: tracks, sounds, patterns, loops, the song and the mixer. "
     "The folder takes has what you sang. Next to it are a MIDI and a WAV file of each track, a WAV file of the full mix, your controller maps and your settings.\n\n"
     "If there is a song, the files hold the song. Otherwise they hold one round of the loops and patterns that are switched on. The WAV files are worked out in the background, "
     "faster than they would play, and you can go on playing. A track can be louder than a 16- or 24-bit file can hold, so 32-bit float is the best choice for them. If you close Synthia before they are done, it ends when they are. Close it a second time to do without the rest of them: the project is safe in any case."},
    {"project.import", "Import Project",
     "Opens a saved project. It replaces everything that is open, and “Bring back the tracks you had before” in the same menu undoes that. Presets and controller maps that you don't have are added; yours are never overwritten. "
     "Your sound card, folders, window and text size stay as they are.\n\nYou can also drop a project's folder on the window."},
    {"track.export", "Export Track",
     "Puts this track into a folder of its own: a file with its sound, pattern, loops and place in the song, a MIDI file and a WAV file. The WAV file has the sound of the track before the mixer. Quality and place are chosen under Save Project. A mic track gets its takes instead of a MIDI file."},
    {"track.import", "Import Track", "Adds a track that Export Track saved, for example from another project. The others stay as they are. The tracks in a project's folder can be added too: drop one of their .json files on the window."},
    {"setups", "Setups", "A setup is everything at once: all tracks with their sounds, patterns, loops and number of notes, the mixer and the tempo. Load one, or save your own."},
    {"transport", "Play, tempo and click", "They work for all tracks together."},
    {"transport.play", "Play", "Starts or stops everything together: the song if Song mode is on, or else the loops and sequencers that are switched on, and the click. The space bar does the same."},
    {"transport.tempo", "Tempo", "The speed in beats per minute. Sequencers, arpeggiators, loops and synced effects all follow it."},
    {"transport.click", "Click", "A click on every beat while playing. It isn't recorded."},
    {"transport.panic", "Panic", "Silences everything at once, for example a note that hangs. Escape does the same."},
    {"size", "Text size", "Makes the whole panel smaller or larger. " SYNTH_CTRL " with plus, minus or 0 does the same."},
    {"settings", "Settings", "Sound card, MIDI keyboard, which tracks your keyboard plays, light or dark, and more."},
    {"bank.switch", "Switch between tracks 1–8 and 9–16", "Controllers have eight faders, and Synthia has up to 16 tracks. This button decides which eight the controller works. On the Akai APC mini mk2 it is Shift, and the track buttons are white for tracks 1 to 8 and light blue for 9 to 16. Selecting a track on the screen switches too."},
    {"map", "Map controls", "Puts the panel into mapping mode: click a control here, then move a knob, fader or button on your MIDI controller, and they belong together. A map for the Akai APC mini mk2 comes with Synthia."},
    {"status", "Status", "The sound card's settings, how busy the processor is, and the last note that came in. Short messages show up here too."},
});

}  // namespace

std::span<const HelpTopic> helpTopics() { return kTopics; }

std::string_view helpId(std::string_view id) {
    if (const auto track = trackIn(id)) return track->rest;
    if (const auto slot = trackIn(id, "slot")) return slot->rest;
    return id.starts_with("selected.") ? id.substr(9) : id;
}

const HelpTopic* findHelp(std::string_view id) {
    for (std::string_view at = helpId(id); !at.empty();) {
        const auto it = std::find_if(kTopics.begin(), kTopics.end(), [&](const HelpTopic& t) { return t.id == at; });
        if (it != kTopics.end()) return &*it;
        const std::size_t dot = at.rfind('.');
        at = dot == std::string_view::npos ? std::string_view{} : at.substr(0, dot);
    }
    return nullptr;
}

const HelpTopic* helpParent(const HelpTopic& topic) {
    struct Belongs {
        std::string_view id, to;
    };
    // Where the id alone doesn't say it.
    constexpr std::array<Belongs, 17> kBelongs{{{"notes.trigger", "env"}, {"notes.glide", "env"}, {"notes.count", "track"}, {"notes.bend", "settings"},
                                                {"tracks.fold", "track"}, {"mixer.key", "mixer"}, {"select", "track"}, {"preset", "track"}, {"loop", "track"}, {"record.into", "track"},
                                                {"voices.add", "track"}, {"voices.remove", "track"}, {"limit", "master"}, {"steps", "seq"},
                                                {"step.editor", "seq"}, {"mix.record", "mix.tape"}, {"mix.play", "mix.tape"}}};
    for (const Belongs& b : kBelongs)
        if (topic.id == b.id || (b.id == "steps" && topic.id.starts_with("steps."))) return findHelp(b.to);
    if (topic.id == "mix.files") return findHelp("mix.tape");
    if (topic.id == "mix.tape") return nullptr;
    const std::size_t dot = topic.id.rfind('.');
    return dot == std::string_view::npos ? nullptr : findHelp(topic.id.substr(0, dot));
}

}  // namespace synth
