// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "midi/alsa_input.h"

#include <alsa/asoundlib.h>

using namespace synth;

namespace {
snd_seq_event_t event(int type) {
    snd_seq_event_t e{};
    e.type = static_cast<snd_seq_event_type_t>(type);
    return e;
}
}  // namespace

TEST_CASE("ALSA events become MIDI messages") {
    auto on = event(SND_SEQ_EVENT_NOTEON);
    on.data.note.channel = 3;
    on.data.note.note = 60;
    on.data.note.velocity = 90;
    REQUIRE(fromAlsa(on));
    CHECK(fromAlsa(on)->isNoteOn());
    CHECK(fromAlsa(on)->channel() == 3);
    on.data.note.velocity = 0;
    CHECK(fromAlsa(on)->isNoteOff());

    auto bend = event(SND_SEQ_EVENT_PITCHBEND);
    for (const auto& [value, raw] : {std::pair{-8192, 0}, std::pair{0, 8192}, std::pair{8191, 16383}}) {
        bend.data.control.value = value;
        const auto e = fromAlsa(bend);
        REQUIRE(e);
        CHECK(((e->data2 << 7) | e->data1) == raw);
    }
    auto cc = event(SND_SEQ_EVENT_CONTROLLER);
    cc.data.control.param = 64;
    cc.data.control.value = 127;
    CHECK(fromAlsa(cc)->isControl(64));
    CHECK_FALSE(fromAlsa(event(SND_SEQ_EVENT_CLOCK)));
    CHECK_FALSE(fromAlsa(event(SND_SEQ_EVENT_SYSEX)));
}

TEST_CASE("only connections that must change are touched") {
    const MidiSource keys{{20, 0}, "Keystation"}, pads{{24, 0}, "Pads"}, pads2{{24, 1}, "Pads"};
    const auto all = planConnections({}, {keys, pads}, "");
    CHECK(all.add == std::vector<MidiPort>{{20, 0}, {24, 0}});
    CHECK(all.drop.empty());
    // Another device arrives while the first one is being played.
    const auto more = planConnections({{20, 0}}, {keys, pads, pads2}, "");
    CHECK(more.add == std::vector<MidiPort>{{24, 0}, {24, 1}});
    CHECK(more.drop.empty());
    const auto one = planConnections({{20, 0}, {24, 0}}, {pads, pads2}, "");
    CHECK(one.add == std::vector<MidiPort>{{24, 1}});
    CHECK(one.drop == std::vector<MidiPort>{{20, 0}});
    CHECK(planConnections({{20, 0}}, {}, "").drop.size() == 1);
}

TEST_CASE("another program's port is only heard when it is chosen") {
    // Lampboard lights a controller's buttons with note-ons. Listening to them left a tone sounding from the start.
    const MidiSource pads{{24, 0}, "APC mini mk2 Contr"}, lights{{129, 0}, "Lampboard out", false};
    CHECK(planConnections({}, {pads, lights}, "").add == std::vector<MidiPort>{{24, 0}});
    CHECK(planConnections({{24, 0}, {129, 0}}, {pads, lights}, "").drop == std::vector<MidiPort>{{129, 0}});
    CHECK(planConnections({}, {pads, lights}, "Lampboard out").add == std::vector<MidiPort>{{24, 0}, {129, 0}});
    // Choosing one device to play on doesn't make the others deaf: their knobs may be assigned to something.
    CHECK(planConnections({{24, 0}}, {pads, lights}, "Keystation").drop.empty());
}

TEST_CASE("unplugging a keyboard lets go of its keys and pedal") {
    HeldKeys h;
    h.track(noteOnEvent(0, 60, 100));
    h.track(noteOnEvent(2, 64, 100));
    h.track(noteOffEvent(0, 60));
    h.track({0xB2, 64, 127});
    const auto out = h.releaseAll();
    REQUIRE(out.size() == 2);
    CHECK(out[0].isControl(64));
    CHECK(out[0].data2 == 0);
    CHECK(out[1].isNoteOff());
    CHECK(out[1].channel() == 2);
    CHECK(h.releaseAll().empty());
}
