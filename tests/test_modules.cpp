// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/denormals.h"
#include "doctest.h"
#include "helpers.h"

#include <set>

using namespace synth;
using namespace test;

TEST_CASE("every parameter starts at its table default and stays in range") {
    auto eng = makeEngine();
    eng->tracks().track(0).forEachGroup([](const char* key, ParamOwner& m) {
        std::set<std::string> ids;
        for (int i = 0; i < m.paramCount(); ++i) {
            const ParamInfo& p = m.paramInfo(i);
            CAPTURE(std::string(key));
            CAPTURE(std::string(p.id));
            CHECK(ids.insert(p.id).second);
            CHECK(m.param(i) == doctest::Approx(p.defaultValue));
            CHECK(sanitizeParam(p, p.defaultValue) == doctest::Approx(p.defaultValue));
            if (p.curve == ParamCurve::Log) CHECK(p.min > 0.f);
            if (p.choices) CHECK(p.max == doctest::Approx(p.min + p.step * static_cast<float>(p.choiceCount - 1)));
            m.setParam(i, 1.0e9f);
            CHECK(m.param(i) == doctest::Approx(p.max));
            m.setParam(i, -1.0e9f);
            CHECK(m.param(i) == doctest::Approx(p.min));
            m.setParam(i, NAN);
            CHECK(m.param(i) == doctest::Approx(p.defaultValue));
        }
    });
}

TEST_CASE("oscillator plays the right pitch") {
    for (const auto& [octave, hz] : {std::pair{0.f, 440}, std::pair{1.f, 880}, std::pair{-1.f, 220}}) {
        Oscillator osc;
        osc.prepare(kRate, 256);
        osc.setNote(69.f);
        osc.setParam(Oscillator::POctave, octave);
        const int crossings = risingCrossings(run(osc, std::vector<float>(48000)));
        CHECK(std::abs(crossings - hz) <= 2);
    }
}

TEST_CASE("oscillator waves stay in range, and octaves are whole steps") {
    Oscillator osc;
    osc.prepare(kRate, 256);
    for (int w = 0; w <= 2; ++w) {
        osc.setParam(Oscillator::PWave, static_cast<float>(w));
        CHECK(peak(run(osc, std::vector<float>(4800))) <= 1.1f);
    }
    osc.setParam(Oscillator::POctave, 0.7f);
    CHECK(osc.param(Oscillator::POctave) == 1.f);
}

TEST_CASE("glide takes the time it says") {
    Oscillator osc;
    osc.prepare(kRate, 256);
    osc.setNote(57.f);                                  // 220 Hz
    run(osc, std::vector<float>(480));
    osc.setNote(69.f, 1.f);                             // up to 440 Hz in one second
    const auto x = run(osc, std::vector<float>(96000));
    const std::vector<float> middle(x.begin() + 21600, x.begin() + 26400), end(x.begin() + 48480, x.end());
    CHECK(risingCrossings(middle) == doctest::Approx(31).epsilon(0.07));  // half way is about 311 Hz
    CHECK(risingCrossings(end) == doctest::Approx(435.6).epsilon(0.01));
}

TEST_CASE("envelope times mean what the knobs say") {
    Envelope env;
    env.prepare(kRate, 256);
    env.setParam(Envelope::PAttack, 0.1f);
    env.setParam(Envelope::PDecay, 0.05f);
    env.setParam(Envelope::PSustain, 0.6f);
    env.setParam(Envelope::PRelease, 0.2f);
    env.noteOn();
    const auto held = run(env, std::vector<float>(48000));
    const auto top = std::max_element(held.begin(), held.end());
    CHECK(static_cast<float>(top - held.begin()) / kRate == doctest::Approx(0.1).epsilon(0.02));
    CHECK(held.back() == doctest::Approx(0.6f).epsilon(0.01));
    env.noteOff();
    const auto off = run(env, std::vector<float>(48000));
    CHECK(off[9600] == doctest::Approx(0.6f * 0.0498f).epsilon(0.05));  // 95% gone after the release time
    CHECK_FALSE(env.active());
}

TEST_CASE("the envelope graph shows what the envelope does") {
    Envelope env;
    env.prepare(kRate, 256);
    env.noteOn();
    auto x = run(env, std::vector<float>(24000));
    env.noteOff();
    const auto tail = run(env, std::vector<float>(24000));
    x.insert(x.end(), tail.begin(), tail.end());
    for (std::size_t i = 100; i < x.size(); i += 997)
        CHECK(std::fabs(envelopeLevel(static_cast<float>(i) / kRate, 0.5f, 0.012f, 0.24f, 0.7f, 0.8f) - x[i]) < 0.01f);
}

TEST_CASE("moving Sustain on a held note doesn't click") {
    Envelope env;
    env.prepare(kRate, 256);
    env.noteOn();
    run(env, std::vector<float>(48000 * 2));
    env.setParam(Envelope::PSustain, 0.1f);
    CHECK(biggestStep(run(env, std::vector<float>(4800))) < 0.01f);
}

TEST_CASE("amp gain and velocity") {
    Amp amp;
    amp.prepare(kRate, 256);
    amp.setParam(Amp::PVelSens, 0.f);
    CHECK(run(amp, std::vector<float>(64, 0.5f)).back() == doctest::Approx(0.5f));
    amp.setParam(Amp::PGain, -6.f);
    CHECK(run(amp, std::vector<float>(9600, 1.f)).back() == doctest::Approx(0.501f).epsilon(0.01));
}

TEST_CASE("noise colors have energy, and tracks don't share the same noise") {
    for (int color = 0; color <= 2; ++color) {
        Noise a, b;
        b.seed(7u);
        for (Noise* n : {&a, &b}) {
            n->prepare(kRate, 256);
            n->setParam(Noise::POn, 1.f);
            n->setParam(Noise::PColor, static_cast<float>(color));
        }
        const auto x = run(a, std::vector<float>(9600)), y = run(b, std::vector<float>(9600));
        CHECK(rms(x) > 0.05f);
        CHECK(x != y);
    }
}

TEST_CASE("filters do what their curves show") {
    struct Case { int on, cut, res; FilterType type; };
    for (const Case c : {Case{FilterBank::PLpOn, FilterBank::PLpCut, FilterBank::PLpRes, FilterType::LowPass},
                         Case{FilterBank::PHpOn, FilterBank::PHpCut, FilterBank::PHpRes, FilterType::HighPass},
                         Case{FilterBank::PBpOn, FilterBank::PBpCut, FilterBank::PBpRes, FilterType::BandPass}}) {
        for (const float hz : {200.f, 1000.f, 5000.f}) {
            FilterBank f;
            f.setParam(FilterBank::PLpOn, 0.f);
            f.setParam(c.on, 1.f);
            f.setParam(c.cut, 1000.f);
            f.setParam(c.res, 0.2f);
            f.prepare(kRate, 256);
            const float gain = rms(run(f, sine(hz, 24000)), 12000) / rms(sine(hz, 24000), 12000);
            CAPTURE(hz);
            CHECK(gain == doctest::Approx(filterGain(c.type, hz, 1000.f, 0.2f)).epsilon(0.06));
        }
    }
}

TEST_CASE("switching filters while a note sounds doesn't click") {
    FilterBank f;
    f.prepare(kRate, 256);
    f.setParam(FilterBank::PLpCut, 300.f);
    const auto x = sine(110.f, 9600);
    const float calm = biggestStep(x);
    run(f, x);
    f.setParam(FilterBank::PHpOn, 1.f);
    CHECK(biggestStep(run(f, x)) < calm * 3.f);
    f.setParam(FilterBank::PLpOn, 0.f);
    f.setParam(FilterBank::PHpOn, 0.f);
    CHECK(biggestStep(run(f, x)) < calm * 3.f);
}

TEST_CASE("lfo rate and shapes") {
    Lfo lfo(Lfo::Target::Pitch);
    lfo.setParam(Lfo::PRate, 2.f);
    for (int w = 0; w <= 2; ++w) {
        lfo.setParam(Lfo::PWave, static_cast<float>(w));
        lfo.prepare(kRate, 256);
        const auto x = run(lfo, std::vector<float>(96000));
        CHECK(std::abs(risingCrossings(x) - 4) <= 1);
        CHECK(peak(x) == doctest::Approx(1.f).epsilon(0.01));
    }
}

TEST_CASE("numbers too small to hear are treated as zero while the guard lives") {
    volatile float tiny = 1e-38f;
    const auto smaller = [&] { return tiny * 0.01f; };
    REQUIRE(smaller() > 0.f);
    {
        const ScopedNoDenormals guard;
        CHECK(smaller() == 0.f);
    }
    CHECK(smaller() > 0.f);
}
