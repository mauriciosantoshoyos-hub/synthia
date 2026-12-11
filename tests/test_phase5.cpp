// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "notes/arpeggiator.h"
#include "notes/sequencer.h"

#include <vector>

TEST_CASE("arp up cycles held notes") {
    synth::Arpeggiator arp;
    arp.setOn(true);
    arp.setPattern(synth::Arpeggiator::Up);
    std::vector<int> notes{60, 64, 67};
    int a = arp.next(notes);
    int b = arp.next(notes);
    int c = arp.next(notes);
    CHECK(a != b);
    CHECK(b != c);
}

TEST_CASE("sequencer fires programmed step") {
    synth::Sequencer seq;
    seq.setOn(true);
    seq.setLength(4);
    seq.step(0).on = true;
    seq.step(0).note = 72;
    int note = 0, vel = 0;
    float gate = 0;
    CHECK(seq.advance(note, vel, gate));
    CHECK(note == 72);
}
