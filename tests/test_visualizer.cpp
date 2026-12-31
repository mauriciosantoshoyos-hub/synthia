// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "gui/mix_picture.h"
#include "gui/theme.h"
#include "helpers.h"

#include <cmath>
#include <cstdint>
#include <numeric>

using namespace synth;
using namespace test;

namespace {

/// The average levels of a mix that is `offset` away from finished songs, everywhere.
Bands usualMix(float offset) {
    Bands out{};
    for (int b = 0; b < kBands; ++b) out[static_cast<std::size_t>(b)] = usualDb(b) + offset;
    return out;
}
void shift(Bands& levels, const ToneRange& r, float db) {
    for (int b = r.first; b <= r.last; ++b) levels[static_cast<std::size_t>(b)] += db;
}

/// Render as the sound card would, while the panel follows in its own rhythm.
void run(AudioEngine& e, MixPicture& m, float seconds, std::vector<MidiEvent> events = {}) {
    for (float t = 0.f; t < seconds; t += 800.f / kRate) {
        render(e, 800, std::move(events));
        events = {};
        m.follow(e);
    }
}

float power(const Bands& b) { return std::accumulate(b.begin(), b.end(), 0.f); }

}  // namespace

TEST_CASE("the visualizer measures tones at their level and in their band") {
    const Fourier fourier(16384);
    for (const float hz : {50.f, 125.f, 440.f, 1000.f, 4000.f, 12500.f}) {
        CAPTURE(hz);
        const std::vector<float> tone = sine(hz, 16384);
        const Bands both = bandPowers(fourier, tone, tone, kRate);
        const auto top = std::max_element(both.begin(), both.end());
        CHECK(std::fabs(std::log2(bandHz(static_cast<int>(top - both.begin())) / hz)) < 0.2f);
        CHECK(power(both) == doctest::Approx(1.f).epsilon(0.05));
        // One side alone has half the power, whichever it is, and sides against each other don't cancel out.
        const std::vector<float> none(tone.size(), 0.f);
        std::vector<float> turned = tone;
        for (float& x : turned) x = -x;
        CHECK(power(bandPowers(fourier, tone, none, kRate)) == doctest::Approx(0.5f).epsilon(0.05));
        CHECK(power(bandPowers(fourier, none, tone, kRate)) == doctest::Approx(0.5f).epsilon(0.05));
        CHECK(power(bandPowers(fourier, tone, turned, kRate)) == doctest::Approx(1.f).epsilon(0.05));
    }
    CHECK(power(bandPowers(fourier, {}, {}, kRate)) == 0.f);
}

TEST_CASE("noise has as much power in the bands as between their edges") {
    // White noise doubles with each octave, so each third of an octave has 1 dB more than the last.
    uint32_t seed = 7;
    std::vector<float> noise(16384 * 8);
    for (float& x : noise) {
        seed = seed * 1664525u + 1013904223u;
        x = static_cast<float>(static_cast<double>(seed) / 2147483648.0 - 1.0);
    }
    const Fourier fourier(16384);
    Bands sum{};
    for (std::size_t i = 0; i < 8; ++i) {
        const std::span<const float> part = std::span(noise).subspan(i * 16384, 16384);
        const Bands one = bandPowers(fourier, part, part, kRate);
        for (std::size_t b = 0; b < kBands; ++b) sum[b] += one[b] / 8.f;
    }
    for (std::size_t b = 8; b < kBands; ++b) {
        const float expected = bandHz(static_cast<int>(b)) * (std::pow(2.f, 1.f / 6.f) - std::pow(2.f, -1.f / 6.f)) / (0.5f * kRate) * 2.f / 3.f;
        CAPTURE(b);
        CHECK(std::fabs(10.f * std::log10(sum[b] / expected)) < 2.f);
    }
}

TEST_CASE("the ranges cover all bands, one after the other") {
    int next = 0;
    for (int i = 0; i < kRanges; ++i) {
        const ToneRange& r = toneRanges()[static_cast<std::size_t>(i)];
        CHECK(r.first == next);
        for (int b = r.first; b <= r.last; ++b) CHECK(rangeOf(b) == i);
        next = r.last + 1;
    }
    CHECK(next == kBands);
}

TEST_CASE("the visualizer finds gaps, however loud the mix is") {
    for (const float offset : {-60.f, -30.f, -10.f}) {
        CAPTURE(offset);
        const Balance fine = judge(usualMix(offset));
        CHECK(fine.heard);
        CHECK(fine.offsetDb == doctest::Approx(offset).epsilon(0.01));
        for (const Coverage c : fine.coverage) CHECK(c == Coverage::Fine);
        CHECK(balanceText(fine).starts_with("No gaps"));
        for (std::size_t i = 0; i < kRanges; ++i) {
            const auto with = [&](float db) {
                Bands levels = usualMix(offset);
                shift(levels, toneRanges()[i], db);
                return judge(levels);
            };
            CAPTURE(i);
            CHECK(with(-12.f).coverage[i] == Coverage::Quiet);
            CHECK(with(-40.f).coverage[i] == Coverage::Empty);
            CHECK(with(12.f).coverage[i] == Coverage::Strong);
            // The others are not blamed for it.
            for (std::size_t k = 0; k < kRanges; ++k)
                if (k != i) CHECK(with(-40.f).coverage[k] == Coverage::Fine);
        }
    }
    Bands levels = usualMix(-30.f);
    shift(levels, toneRanges()[0], -50.f);
    shift(levels, toneRanges()[2], -50.f);
    shift(levels, toneRanges()[5], 12.f);
    CHECK(balanceText(judge(levels)) == "Nearly empty: Deep bass, low mids. Strong: Highs. Click a range to read what to do about it.");
    Bands silence;
    silence.fill(kBandFloor);
    CHECK_FALSE(judge(silence).heard);
}

TEST_CASE("the visualizer follows the mix, tells the tracks apart, and stands still afterwards") {
    auto e = makeEngine();
    MixPicture m;
    CHECK_FALSE(m.balance().heard);
    CHECK(m.average()[10] == kBandFloor);
    e->clock().setPlaying(false);
    e->tracks().setTrackCount(2);
    e->tracks().setRouting(Routing::ByChannel);
    for (int v = 0; v < 2; ++v) {
        Track& t = e->tracks().track(v);
        t.osc().setParam(Oscillator::PWave, 0.f);
        t.filters().setParam(FilterBank::PLpOn, 0.f);
    }
    // Nobody watches yet.
    run(*e, m, 0.5f, {noteOnEvent(0, 45, 100), noteOnEvent(1, 93, 100)});
    CHECK(m.columns().empty());

    e->watchMix(true);
    run(*e, m, 2.f);
    CHECK(m.balance().heard);
    const auto bandOf = [](float hz) { return static_cast<int>(std::lround(17.f + 3.f * std::log2(hz / 1000.f))); };
    const int low = bandOf(110.f), high = bandOf(1760.f);
    CHECK(m.share(0, low) > 0.95f);
    CHECK(m.share(1, high) > 0.95f);
    CHECK(m.shareOfRange(0, toneRanges()[static_cast<std::size_t>(rangeOf(low))]) > 0.9f);
    CHECK(m.columns().back().tracks[0] > 0.01f);
    CHECK(m.columns().back().tracks[2] == 0.f);
    CHECK(m.columns().back().mix[0] > 0.01f);

    // A muted track leaves the picture, although it plays on.
    FinalMixer& mix = e->tracks().mixer();
    const float before = m.average()[static_cast<std::size_t>(high)];
    mix.setMuted(1, true);
    m.follow(*e);
    CHECK_FALSE(m.audible(1));
    CHECK(m.average()[static_cast<std::size_t>(high)] < before - 30.f);
    CHECK(m.share(1, high) == 0.f);
    run(*e, m, 14.f);
    CHECK(m.average()[static_cast<std::size_t>(high)] < before - 30.f);
    CHECK(m.columns().size() == MixPicture::kColumns);
    CHECK(m.columns().back().tracks[1] == 0.f);

    // It is back at once. A solo of another track does the same as a mute.
    mix.setMuted(1, false);
    m.follow(*e);
    CHECK(m.average()[static_cast<std::size_t>(high)] == doctest::Approx(before).epsilon(0.05));
    mix.setSoloed(0, true);
    m.follow(*e);
    CHECK_FALSE(m.audible(1));
    mix.setSoloed(0, false);
    e->setMuted(true);
    m.follow(*e);
    CHECK_FALSE(m.balance().heard);
    CHECK_FALSE(m.audible(MixPicture::kTape));
    e->setMuted(false);
    mix.setMuted(1, true);
    m.follow(*e);
    CHECK(m.balance().heard);

    // A pause in the music is part of it. After the end, the last picture stays.
    run(*e, m, 0.1f, {noteOffEvent(0, 45), noteOffEvent(1, 93)});
    run(*e, m, 4.f);
    const Bands average = m.average();
    const float shown = std::accumulate(m.columns().begin(), m.columns().end(), 0.f, [](float sum, const auto& c) { return sum + c.mix[0]; });
    run(*e, m, 5.f);
    CHECK(m.average() == average);
    CHECK(std::accumulate(m.columns().begin(), m.columns().end(), 0.f, [](float sum, const auto& c) { return sum + c.mix[0]; }) == doctest::Approx(shown));
    CHECK(m.now()[static_cast<std::size_t>(low)] == kBandFloor);

    // What begins then counts at once, without the old average.
    e->tracks().mixer().setMuted(0, true);
    e->tracks().mixer().setMuted(1, false);
    run(*e, m, 1.f, {noteOnEvent(1, 93, 100)});
    CHECK(m.average()[static_cast<std::size_t>(low)] < m.average()[static_cast<std::size_t>(high)] - 30.f);
    m.clear();
    CHECK(m.columns().empty());
    CHECK_FALSE(m.balance().heard);
}

TEST_CASE("track colors stand out from the graphs in both themes, whatever the user picks") {
    for (const bool dark : {false, true}) {
        const ImVec4 background = makeTheme(dark).graph;
        for (const float grey : {0.f, 0.5f, 1.f}) CHECK(contrastRatio(standOut({grey, grey, grey, 1.f}, background, 1.8f), background) >= 1.8f);
        // The colors that tracks get by themselves are shown as they are.
        for (const Rgb c : kTrackColors) {
            const ImVec4 color(static_cast<float>(c >> 16) / 255.f, static_cast<float>((c >> 8) & 255u) / 255.f, static_cast<float>(c & 255u) / 255.f, 1.f);
            CHECK(contrastRatio(color, background) >= 2.9f);
        }
    }
}
