// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "midi/win_input.h"

using namespace synth;

TEST_CASE("Windows' packed messages become MIDI messages") {
    REQUIRE(fromWinMm(0x5A3C93));
    CHECK(fromWinMm(0x5A3C93)->isNoteOn());
    CHECK(fromWinMm(0x5A3C93)->channel() == 3);
    CHECK(fromWinMm(0x5A3C93)->data1 == 60);
    CHECK(fromWinMm(0x5A3C93)->data2 == 90);
    CHECK(fromWinMm(0x003C90)->isNoteOff());
    CHECK(fromWinMm(0x7F40B0)->isControl(64));
    for (const uint32_t ignored : {0xF8u, 0xFEu, 0x3C40A0u, 0x05C0u, 0x40D0u, 0x3Cu}) CHECK_FALSE(fromWinMm(ignored));
}

TEST_CASE("the second port's lights go to the second output") {
    CHECK(outputNameFor("APC mini mk2") == "APC mini mk2");
    CHECK(outputNameFor("MIDIIN2 (APC mini mk2)") == "MIDIOUT2 (APC mini mk2)");
}

TEST_CASE("MIDI on Windows starts and stops, with or without devices") {
    WinMidiInput midi;
    REQUIRE(midi.start([](const MidiEvent&, const std::string&, bool) {}));
    midi.select("nothing");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(midi.heard().size() <= midi.devices().size());
}
