// SPDX-License-Identifier: GPL-3.0-or-later
// Situations that went wrong once: settings that change in the middle of a note, hosts that jump, floods.
#include "doctest.h"
#include "helpers.h"

using namespace synth;
using namespace test;

namespace {
/// Render `frames`, calling `change` once at the start of the block that holds sample `at`.
std::vector<float> renderWithChange(AudioEngine& e, int frames, int at, const std::function<void()>& change) {
    auto x = render(e, at);
    change();
    const auto y = render(e, frames - at);
    x.insert(x.end(), y.begin(), y.end());
    return leftOf(x);
}
int soundingTracks(AudioEngine& e) {
    int n = 0;
    for (int i = 0; i < kMaxTracks; ++i) n += e.tracks().track(i).env().stage() != Envelope::Stage::Idle &&
                                             e.tracks().track(i).env().stage() != Envelope::Stage::Release;
    return n;
}
}  // namespace

TEST_CASE("changing the routing while a key is down leaves no note hanging") {
    for (const Routing from : {Routing::ByChannel, Routing::RoundRobin}) {
        auto e = makeEngine();
        e->tracks().setRouting(from);
        render(*e, 2560, {noteOnEvent(0, 60, 100), noteOnEvent(0, 64, 100)});
        e->tracks().setRouting(from == Routing::ByChannel ? Routing::RoundRobin : Routing::ByChannel);
        render(*e, 2560, {noteOffEvent(0, 60), noteOffEvent(0, 64)});
        CHECK(soundingTracks(*e) == 0);
    }
}

TEST_CASE("controllers that move while a track is switched off are right when it comes back") {
    auto e = makeEngine();
    e->tracks().setTrackCount(2);
    render(*e, 512, {MidiEvent{0xE1, 127, 127}});  // track 2 bent all the way up
    e->tracks().setTrackCount(1);
    render(*e, 5120);
    render(*e, 512, {MidiEvent{0xE1, 0, 64}});     // the wheel springs back
    e->tracks().setTrackCount(2);
    const auto x = leftOf(render(*e, 48000, {noteOnEvent(1, 69, 100)}));
    CHECK(risingCrossings(x) == doctest::Approx(440).epsilon(0.01));
}

TEST_CASE("steps neither repeat nor go missing when a host rounds its position") {
    auto e = makeEngine();
    e->clock().setBpm(133.f);
    Track& v = e->tracks().track(0);
    v.arp().setParam(Arpeggiator::POn, 1.f);
    v.arp().setParam(Arpeggiator::POctaves, 2.f);  // two notes in turn, so a repeated step shows as a change
    render(*e, 256, {noteOnEvent(0, 60, 100)});
    std::vector<float> out(256);
    int steps = 0, last = -1;
    const double perBlock = 128.0 * 133.0 / 60.0 / 48000.0;
    const int blocks = 40000;
    for (int b = 0; b < blocks; ++b) {
        const double exact = perBlock * b;
        e->clock().syncTo(std::round(exact * 1920.0) / 1920.0);  // 1920 ticks per beat
        e->process(out.data(), 128, nullptr, 0);
        const int now = v.soundingNote();
        steps += now >= 0 && now != last;
        last = now;
    }
    CHECK(std::abs(steps - static_cast<int>(std::ceil(perBlock * blocks / 0.25))) <= 1);
}

TEST_CASE("sequencers that start at different times stay in step") {
    auto e = makeEngine();
    for (int v = 0; v < 2; ++v)
        for (int i = 0; i < 16; ++i) e->tracks().track(v).seq().setStep(i, {true, 60, 100, 0.5f});
    e->tracks().track(0).seq().setParam(Sequencer::POn, 1.f);
    render(*e, 6000 * 5 + 700);
    e->tracks().track(1).seq().setParam(Sequencer::POn, 1.f);
    render(*e, 6000 * 9);
    CHECK(e->tracks().track(0).seq().position() == e->tracks().track(1).seq().position());
}

TEST_CASE("a step's note ends when the host jumps back a little") {
    auto e = makeEngine();
    Track& v = e->tracks().track(0);
    v.seq().setParam(Sequencer::POn, 1.f);
    v.seq().setParam(Sequencer::PRate, 0.f);  // quarter notes
    v.seq().setStep(7, {true, 60, 100, 0.5f});
    std::vector<float> out(512);
    const auto run = [&](double beat, int blocks) {
        for (int b = 0; b < blocks; ++b) {
            e->clock().syncTo(beat + b * 256.0 / 24000.0);
            e->process(out.data(), 256, nullptr, 0);
        }
    };
    run(6.9, 20);
    CHECK(v.soundingNote() == 60);
    run(5.6, 5);
    CHECK(v.soundingNote() == -1);
}

TEST_CASE("a new held chord starts the arpeggio from its first note") {
    auto e = makeEngine();
    Track& v = e->tracks().track(0);
    v.arp().setParam(Arpeggiator::POn, 1.f);
    v.arp().setParam(Arpeggiator::PHold, 1.f);
    render(*e, 6000 + 256, {noteOnEvent(0, 40, 100), noteOnEvent(0, 44, 100), noteOffEvent(0, 40), noteOffEvent(0, 44)});
    render(*e, 5632, {noteOnEvent(0, 60, 100), noteOnEvent(0, 64, 100), noteOnEvent(0, 67, 100), noteOffEvent(0, 60),
                      noteOffEvent(0, 64), noteOffEvent(0, 67)});
    render(*e, 512);
    CHECK(v.soundingNote() == 60);
}

TEST_CASE("choices can change in the middle of a note without a click") {
    struct Change {
        const char* what;
        std::function<void(Track&)> before, change;
        float limit;
    };
    const auto set = [](ParamOwner& m, int i, float v) { m.setParam(i, v); };
    const std::vector<Change> changes{
        {"distortion mode", [&](Track& v) { v.dist().setOn(true); set(v.dist(), DistortionFx::PDrive, 0.6f); },
         [&](Track& v) { set(v.dist(), DistortionFx::PMode, 2); }, 0.05f},
        {"phaser stages", [&](Track& v) { v.phaser().setOn(true); set(v.phaser(), PhaserFx::PMix, 1); },
         [&](Track& v) { set(v.phaser(), PhaserFx::PStages, 12); }, 0.05f},
        {"reverb size", [&](Track& v) { v.reverb().setOn(true); set(v.reverb(), ReverbFx::PMix, 1); },
         [&](Track& v) { set(v.reverb(), ReverbFx::PSize, 0.1f); }, 0.05f},
        {"reverb type", [&](Track& v) { v.reverb().setOn(true); set(v.reverb(), ReverbFx::PMix, 1); },
         [&](Track& v) { set(v.reverb(), ReverbFx::PType, 2); }, 0.05f},
        {"compressor threshold", [&](Track& v) { v.comp().setOn(true); set(v.comp(), CompressorFx::PThresh, 0); },
         [&](Track& v) { set(v.comp(), CompressorFx::PThresh, -50); }, 0.05f},
        {"fewer phaser stages", [&](Track& v) { v.phaser().setOn(true); set(v.phaser(), PhaserFx::PStages, 12); },
         [&](Track& v) { set(v.phaser(), PhaserFx::PStages, 4); }, 0.03f},
        {"EQ gain", [&](Track& v) { v.eq().setOn(true); set(v.eq(), EqFx::PHiG, 12); },
         [&](Track& v) { set(v.eq(), EqFx::PHiG, -12); }, 0.03f},
        {"distortion tone", [&](Track& v) { v.dist().setOn(true); set(v.dist(), DistortionFx::PTone, 500); },
         [&](Track& v) { set(v.dist(), DistortionFx::PTone, 12000); }, 0.03f},
        {"echo style", [&](Track& v) { v.delay().setOn(true); set(v.delay(), DelayFx::PTime, 0.1f); },
         [&](Track& v) { set(v.delay(), DelayFx::PPing, 1); }, 0.05f},
    };
    for (const Change& c : changes) {
        for (const int at : {23808, 24064, 24320, 24576}) {
            auto e = makeEngine();
            Track& v = e->tracks().track(0);
            c.before(v);
            render(*e, 256, {noteOnEvent(0, 45, 100)});
            const auto x = renderWithChange(*e, 36000, at, [&] { c.change(v); });
            CAPTURE(std::string(c.what));
            CHECK(biggestStep(x, 20000) < c.limit);
        }
    }
}

TEST_CASE("switching between waves fades") {
    // Right after a switch the sound must still be close to what the old wave would have given.
    for (int samples = 300; samples < 2300; samples += 37) {
        for (int from = 0; from < 3; ++from) {
            Oscillator kept, switched;
            for (Oscillator* o : {&kept, &switched}) {
                o->prepare(kRate, 256);
                o->setParam(Oscillator::PWave, static_cast<float>(from));
                o->setNote(33.f);
                run(*o, std::vector<float>(static_cast<std::size_t>(samples)));
            }
            switched.setParam(Oscillator::PWave, static_cast<float>((from + 1) % 3));
            const auto a = run(kept, std::vector<float>(1)), b = run(switched, std::vector<float>(1));
            CHECK(std::fabs(a[0] - b[0]) < 0.02f);
        }
    }
}

TEST_CASE("a synced tremolo pulses on the beat") {
    auto e = makeEngine();
    Track& v = e->tracks().track(0);
    v.filters().setParam(FilterBank::PLpOn, 0.f);
    v.env().setParam(Envelope::PSustain, 1.f);
    v.tremolo().setOn(true);
    v.tremolo().setParam(TremoloFx::PShape, 1.f);
    v.tremolo().setParam(TremoloFx::PDepth, 1.f);
    v.tremolo().setParam(TremoloFx::PSync, 9.f);  // a quarter note: 24000 samples at 120 BPM
    render(*e, 7000);
    render(*e, 5000, {noteOnEvent(0, 69, 100)});
    const auto x = leftOf(render(*e, 96000));     // starts at sample 12000, in the closed half
    CHECK(peak({x.begin() + 500, x.begin() + 11500}) < 0.01f);
    CHECK(peak({x.begin() + 12500, x.begin() + 23500}) > 0.1f);
    CHECK(peak({x.begin() + 24500, x.begin() + 35500}) < 0.01f);
}

TEST_CASE("a note after a pause starts exactly like the first one") {
    const auto play = [](bool usedBefore) {
        auto e = makeEngine();
        Track& v = e->tracks().track(0);
        v.env().setParam(Envelope::PRelease, 0.01f);
        for (Effect* fx : v.effects()) fx->setOn(usedBefore);
        if (usedBefore) {
            v.reverb().setParam(ReverbFx::PDecay, 0.1f);
            v.delay().setParam(DelayFx::PTime, 0.01f);
            v.filters().setParam(FilterBank::PLpCut, 9000.f);
            v.mix().setParam(Mixer::POsc, 1.f);
            render(*e, 4800, {noteOnEvent(0, 60, 127), noteOffEvent(0, 60)});
            render(*e, 96000);
            CHECK_FALSE(v.awake());
            for (Effect* fx : v.effects()) fx->setOn(false);
        }
        v.filters().setParam(FilterBank::PLpCut, 300.f);
        v.mix().setParam(Mixer::POsc, 0.5f);
        return leftOf(render(*e, 4800, {noteOnEvent(0, 48, 90)}));
    };
    const auto fresh = play(false), later = play(true);
    float difference = 0.f;
    for (std::size_t i = 0; i < fresh.size(); ++i) difference = std::max(difference, std::fabs(fresh[i] - later[i]));
    CHECK(difference < 1.0e-4f);
}

TEST_CASE("a flood of controller messages can't swallow a note-off") {
    auto e = makeEngine();
    render(*e, 256, {noteOnEvent(0, 60, 100)});
    std::vector<MidiEvent> flood;
    for (int i = 0; i < 400; ++i) flood.push_back({0xB0, 1, static_cast<uint8_t>(i % 128)});
    flood.push_back(noteOffEvent(0, 60));
    render(*e, 256, flood);
    CHECK(e->tracks().track(0).env().stage() == Envelope::Stage::Release);
}

TEST_CASE("all notes off reaches only the track on its channel") {
    auto e = makeEngine();
    render(*e, 256, {noteOnEvent(0, 60, 100), noteOnEvent(1, 64, 100)});
    render(*e, 256, {MidiEvent{0xB1, 123, 0}});
    CHECK(e->tracks().track(0).soundingNote() == 60);
    CHECK(e->tracks().track(1).soundingNote() == -1);
}

TEST_CASE("reset all controllers centers the wheel and lifts the pedal") {
    auto e = makeEngine();
    render(*e, 256, {MidiEvent{0xE0, 127, 127}, MidiEvent{0xB0, 64, 127}, noteOnEvent(0, 60, 100), noteOffEvent(0, 60)});
    CHECK(e->tracks().track(0).soundingNote() == 60);
    render(*e, 256, {MidiEvent{0xB0, 121, 0}});
    CHECK(e->tracks().track(0).soundingNote() == -1);
    CHECK(risingCrossings(leftOf(render(*e, 48000, {noteOnEvent(0, 69, 100)}))) == doctest::Approx(440).epsilon(0.01));
}

TEST_CASE("round robin takes a track that is fading out before one the pedal holds") {
    auto e = makeEngine();
    e->tracks().setTrackCount(2);
    e->tracks().setRouting(Routing::RoundRobin);
    render(*e, 256, {MidiEvent{0xB0, 64, 127}, noteOnEvent(0, 60, 100), noteOffEvent(0, 60)});  // track 1, pedal
    e->tracks().track(1).handleMidi(noteOnEvent(0, 64, 100));                                   // track 2 fades out
    e->tracks().track(1).handleMidi(MidiEvent{0xB0, 64, 0});
    e->tracks().track(1).handleMidi(noteOffEvent(0, 64));
    render(*e, 256);
    render(*e, 256, {noteOnEvent(0, 72, 100)});
    CHECK(e->tracks().track(0).soundingNote() == 60);
    CHECK(e->tracks().track(1).soundingNote() == 72);
}

TEST_CASE("nonsense from a host is ignored") {
    auto e = makeEngine();
    e->clock().setBpm(NAN);
    CHECK(e->clock().bpm() == 120.f);
    e->tracks().track(0).arp().setParam(Arpeggiator::POn, 1.f);
    for (const double beat : {static_cast<double>(NAN), static_cast<double>(INFINITY), -1.0e300, -3.7}) {
        e->clock().syncTo(beat);
        CHECK(peak(render(*e, 512, {noteOnEvent(0, 60, 100)})) <= 1.f);
    }
}

TEST_CASE("LFO 1 only offers what it does") {
    auto e = makeEngine();
    CHECK(e->tracks().track(0).lfo1().paramCount() == 4);
    CHECK(e->tracks().track(0).lfo2().paramCount() == 5);
}
