// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "midi/mac_input.h"
#include "midi/mac_output.h"

using namespace synth;

TEST_CASE("MIDI on macOS starts and stops, with or without devices") {
    MacMidiInput midi;
    if (!midi.start([](const MidiEvent&, const std::string&, bool) {})) {
        CHECK_FALSE(midi.error().empty());  // a computer without a user logged in may have no MIDI
        return;
    }
    midi.select("nothing");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(midi.heard().size() <= midi.devices().size());
    MacMidiOutput output;
    output.send("no such device", noteOnEvent(0, 60, 1));
    output.send("no such device", std::vector<uint8_t>{0xF0, 1, 0xF7});
}
