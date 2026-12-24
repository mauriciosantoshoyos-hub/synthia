// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef DISTRHO_PLUGIN_INFO_H_INCLUDED
#define DISTRHO_PLUGIN_INFO_H_INCLUDED

#define DISTRHO_PLUGIN_BRAND "Synthia"
#define DISTRHO_PLUGIN_NAME "Synthia"
#define DISTRHO_PLUGIN_URI "https://github.com/mauriciosantoshoyos-hub/synthia"
#define DISTRHO_PLUGIN_CLAP_ID "io.github.mauriciosantoshoyos-hub.synthia"

#define DISTRHO_PLUGIN_BRAND_ID Synt
#define DISTRHO_PLUGIN_UNIQUE_ID Syn1

// The panel is not hosted in plugins yet (spec: Phase 8). Hosts show their own controls instead.
#define DISTRHO_PLUGIN_HAS_UI 0
#define DISTRHO_PLUGIN_IS_RT_SAFE 1
#define DISTRHO_PLUGIN_IS_SYNTH 1
#define DISTRHO_PLUGIN_NUM_INPUTS 0
#define DISTRHO_PLUGIN_NUM_OUTPUTS 2
#define DISTRHO_PLUGIN_WANT_MIDI_INPUT 1
#define DISTRHO_PLUGIN_WANT_STATE 1
#define DISTRHO_PLUGIN_WANT_FULL_STATE 1
#define DISTRHO_PLUGIN_WANT_TIMEPOS 1

#define DISTRHO_PLUGIN_CLAP_FEATURES "instrument", "synthesizer", "stereo"
#define DISTRHO_PLUGIN_VST3_CATEGORIES "Instrument|Synth|Stereo"

#endif
