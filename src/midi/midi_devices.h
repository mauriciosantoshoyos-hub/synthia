// SPDX-License-Identifier: GPL-3.0-or-later
// The system's own way to MIDI devices. SYNTH_WITH_MIDI is defined when there is one.
#pragma once

#if defined(SYNTH_WITH_ALSA)
#include "midi/alsa_input.h"
#include "midi/alsa_output.h"
#define SYNTH_WITH_MIDI
namespace synth {
using MidiInput = AlsaMidiInput;
using MidiOutput = AlsaMidiOutput;
}  // namespace synth
#elif defined(SYNTH_WITH_WINMM)
#include "midi/win_input.h"
#include "midi/win_output.h"
#define SYNTH_WITH_MIDI
namespace synth {
using MidiInput = WinMidiInput;
using MidiOutput = WinMidiOutput;
}  // namespace synth
#elif defined(SYNTH_WITH_COREMIDI)
#include "midi/mac_input.h"
#include "midi/mac_output.h"
#define SYNTH_WITH_MIDI
namespace synth {
using MidiInput = MacMidiInput;
using MidiOutput = MacMidiOutput;
}  // namespace synth
#endif
