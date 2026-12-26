// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "helpers.h"

#include <memory>

using namespace synth;
using namespace test;

namespace {
std::vector<float> impulse(int n) {
    std::vector<float> x(static_cast<std::size_t>(n), 0.f);
    x[0] = 1.f;
    return x;
}
float magnitudeAt(const std::vector<float>& x, float hz, std::size_t from) {
    double re = 0, im = 0;
    for (std::size_t i = from; i < x.size(); ++i) {
        re += static_cast<double>(x[i]) * std::cos(6.283185307 * hz * static_cast<double>(i) / kRate);
        im += static_cast<double>(x[i]) * std::sin(6.283185307 * hz * static_cast<double>(i) / kRate);
    }
    return static_cast<float>(2.0 * std::sqrt(re * re + im * im) / static_cast<double>(x.size() - from));
}
}  // namespace

TEST_CASE("every effect stays finite and bounded with every knob at either end") {
    for (const float extreme : {0.f, 1.f}) {
        auto eng = makeEngine();
        for (Effect* fx : eng->tracks().track(0).effects()) {
            for (int i = 1; i < fx->paramCount(); ++i)
                fx->setParam(i, extreme > 0.f ? fx->paramInfo(i).max : fx->paramInfo(i).min);
            fx->setOn(true);
            CAPTURE(std::string(fx->paramInfo(0).id));
            CAPTURE(extreme);
            const auto [l, r] = run(*fx, sine(220.f, 96000, 0.5f));
            CHECK(peak(l) < 25.f);  // the compressor's full makeup alone is a factor of 16
            CHECK(peak(r) < 25.f);
        }
    }
}

TEST_CASE("an effect that is off changes nothing, and switching it doesn't click") {
    auto eng = makeEngine();
    const auto x = sine(110.f, 24576, 0.5f);
    for (Effect* fx : eng->tracks().track(0).effects()) {
        CAPTURE(std::string(fx->paramInfo(0).id));
        CHECK(run(*fx, x).first == x);
        if (std::string(fx->paramInfo(0).id) == "crush.on") continue;  // its whole point is steps
        const auto y = run(*fx, x, [&](int at) {
            if (at == 8192) fx->setOn(true);
            if (at == 16384) fx->setOn(false);
        });
        CHECK(biggestStep(y.first) < 0.05f);
        fx->reset();
    }
}

TEST_CASE("phaser with high feedback doesn't blow up") {
    PhaserFx p;
    p.prepare(kRate, 256);
    p.setOn(true);
    p.setParam(PhaserFx::PMix, 1.f);
    p.setParam(PhaserFx::PFb, 0.95f);
    CHECK(peak(run(p, sine(220.f, 480000, 0.5f)).first) < 12.f);
}

TEST_CASE("oversampling keeps distortion from folding back") {
    DistortionFx d;
    d.prepare(kRate, 256);
    d.setOn(true);
    d.setParam(DistortionFx::PMode, 1.f);
    d.setParam(DistortionFx::PDrive, 0.6f);
    d.setParam(DistortionFx::PTone, 12000.f);
    // The 5th harmonic of 7 kHz lies at 35 kHz. Without oversampling it folds back to 13 kHz.
    const auto y = run(d, sine(7000.f, 48000, 0.5f)).first;
    CHECK(magnitudeAt(y, 13000.f, 4800) < 0.02f * magnitudeAt(y, 7000.f, 4800));
}

TEST_CASE("distortion stays about as loud as its input at any drive") {
    for (int mode = 0; mode <= 2; ++mode) {
        for (const float drive : {0.f, 0.5f, 1.f}) {
            DistortionFx d;
            d.prepare(kRate, 256);
            d.setOn(true);
            d.setParam(DistortionFx::PMode, static_cast<float>(mode));
            d.setParam(DistortionFx::PDrive, drive);
            const float db = linToDb(rms(run(d, sine(220.f, 24000, 0.5f)).first, 4800) / 0.3536f);
            CAPTURE(mode);
            CAPTURE(drive);
            CHECK(std::fabs(db) < 5.f);
        }
    }
}

TEST_CASE("mixing in distortion doesn't hollow out the dry sound") {
    DistortionFx d;
    d.prepare(kRate, 256);
    d.setOn(true);
    d.setParam(DistortionFx::PDrive, 0.f);
    d.setParam(DistortionFx::PMix, 0.5f);
    d.setParam(DistortionFx::PTone, 12000.f);
    const float hz = 1600.f;  // half a cycle is 15 samples, the oversampler's delay
    CHECK(magnitudeAt(run(d, sine(hz, 24000, 0.2f)).first, hz, 4800) > 0.17f);
}

TEST_CASE("compressor curve") {
    CHECK(compressorGainDb(-30.f, -18.f, 4.f, 6.f) == 0.f);
    CHECK(compressorGainDb(-6.f, -18.f, 4.f, 6.f) == doctest::Approx(-9.f));
    CHECK(compressorGainDb(-18.f, -18.f, 4.f, 6.f) == doctest::Approx(-0.5625f));  // inside the knee
    CHECK(compressorGainDb(-18.f, -18.f, 4.f, 0.f) == doctest::Approx(0.f));
    CompressorFx c;
    c.prepare(kRate, 256);
    c.setOn(true);
    const auto y = run(c, std::vector<float>(48000, 0.5f)).first;
    CHECK(linToDb(y.back() / 0.5f) == doctest::Approx(compressorGainDb(linToDb(0.5f), -18.f, 4.f, 6.f)).epsilon(0.02));
}

TEST_CASE("the EQ matches its curve") {
    EqFx eq;
    eq.setParam(EqFx::PLoG, 9.f);
    eq.setParam(EqFx::PMidG, -8.f);
    eq.setParam(EqFx::PHiG, 6.f);
    const EqBands bands = designEq(eq.settings(), kRate);
    for (const float hz : {40.f, 1200.f, 15000.f}) {
        eq.prepare(kRate, 256);
        eq.setOn(true);
        const float db = linToDb(magnitudeAt(run(eq, sine(hz, 48000, 0.1f)).first, hz, 9600) / 0.1f);
        CAPTURE(hz);
        CHECK(db == doctest::Approx(eqGainDb(bands, hz, kRate)).epsilon(0.03));
    }
    CHECK(eqGainDb(bands, 25.f, kRate) == doctest::Approx(9.f).epsilon(0.05));
}

TEST_CASE("delay repeats at its time, and fades by its feedback") {
    DelayFx d;
    d.prepare(kRate, 256);
    d.setOn(true);
    d.setParam(DelayFx::PTime, 0.1f);
    d.setParam(DelayFx::PFb, 0.5f);
    d.setParam(DelayFx::PMix, 1.f);
    d.setParam(DelayFx::PTone, 20000.f);
    const auto y = run(d, impulse(24000)).first;
    const auto at = [&](int i) { return peak({y.begin() + i - 5, y.begin() + i + 20}); };
    CHECK(at(4800) > 0.5f);
    CHECK(at(9600) / at(4800) == doctest::Approx(0.5f * 0.9f).epsilon(0.2));
    CHECK(peak({y.begin() + 5200, y.begin() + 9500}) < 0.001f);
}

TEST_CASE("ping-pong really alternates sides") {
    DelayFx d;
    d.prepare(kRate, 256);
    d.setOn(true);
    d.setParam(DelayFx::PTime, 0.1f);
    d.setParam(DelayFx::PFb, 0.7f);
    d.setParam(DelayFx::PMix, 1.f);
    d.setParam(DelayFx::PPing, 1.f);
    const auto [l, r] = run(d, impulse(24000));
    const auto at = [](const std::vector<float>& x, int i) { return peak({x.begin() + i - 5, x.begin() + i + 20}); };
    CHECK(at(l, 4800) > 10.f * at(r, 4800));
    CHECK(at(r, 9600) > 10.f * at(l, 9600));
    CHECK(at(l, 14400) > 10.f * at(r, 14400));
}

TEST_CASE("an echo survives switching the delay off, even before it is first heard") {
    DelayFx d;
    d.prepare(kRate, 256);
    d.setOn(true);
    d.setParam(DelayFx::PTime, 1.f);
    d.setParam(DelayFx::PMix, 0.5f);
    const auto y = run(d, impulse(96000), [&](int at) { if (at == 4864) d.setOn(false); }).first;
    CHECK(peak(y, 47000) > 0.1f);
    run(d, std::vector<float>(48000 * 20, 0.f));
    CHECK_FALSE(d.hasTail());
}

TEST_CASE("synced delay follows the tempo") {
    CHECK(delaySeconds(0, 0.3f, 120.f) == doctest::Approx(0.3f));
    CHECK(delaySeconds(6, 0.3f, 120.f) == doctest::Approx(0.25f));      // 1/8
    CHECK(delaySeconds(7, 0.3f, 120.f) == doctest::Approx(0.375f));     // dotted 1/8
    CHECK(delaySeconds(14, 0.3f, 40.f) == doctest::Approx(6.f));        // a whole note at the slowest tempo
}

TEST_CASE("reverb decay time is the Decay knob, and the types differ") {
    std::vector<std::vector<float>> tails;
    for (int type = 0; type <= 2; ++type) {
        ReverbFx r;
        r.prepare(kRate, 256);
        r.setOn(true);
        r.setParam(ReverbFx::PType, static_cast<float>(type));
        r.setParam(ReverbFx::PDecay, 2.f);
        r.setParam(ReverbFx::PDamp, 0.f);
        r.setParam(ReverbFx::PMix, 1.f);
        const auto y = run(r, impulse(144000)).first;
        const float early = rms({y.begin() + 9600, y.begin() + 14400}), late = rms({y.begin() + 57600, y.begin() + 62400});
        CAPTURE(type);
        CHECK(linToDb(late / early) == doctest::Approx(-30.f).epsilon(0.1));  // one second is half of 60 dB
        tails.push_back(y);
    }
    CHECK(tails[0] != tails[1]);
    CHECK(tails[1] != tails[2]);
}

TEST_CASE("tremolo dips to silence at full depth") {
    CHECK(tremoloGain(0, 0.75f, 1.f) == doctest::Approx(0.f));
    CHECK(tremoloGain(1, 0.2f, 1.f) == 1.f);
    CHECK(tremoloGain(1, 0.7f, 0.5f) == 0.5f);
}
