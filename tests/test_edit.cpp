// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "edit/sound_edit.h"
#include "edit/take_edit.h"
#include "helpers.h"

#include <cmath>
#include <numeric>
#include <random>

using namespace synth;

namespace {

constexpr double kRateD = 48000.0;
constexpr int kEdge = 96;  // 2 ms

/// A recording whose samples say where they are: 1, 2, 3 …
std::vector<float> counting(int frames) {
    std::vector<float> x(static_cast<std::size_t>(frames));
    std::iota(x.begin(), x.end(), 1.f);
    return x;
}

std::vector<float> render(const Sound& s, const std::vector<float>& original, std::size_t block = 1u << 20) {
    std::vector<float> out(static_cast<std::size_t>(soundFrames(s)));
    for (std::size_t at = 0; at < out.size(); at += block) {
        const std::span<float> part = std::span(out).subspan(at, std::min(block, out.size() - at));
        renderSound(s, static_cast<int64_t>(at), part, 1, kRateD, [&](int64_t from, std::span<float> to) {
            REQUIRE(from >= 0);
            REQUIRE(static_cast<std::size_t>(from) + to.size() <= original.size());
            std::copy_n(original.begin() + from, to.size(), to.begin());
        });
    }
    return out;
}

/// The largest step from one sample to the next.
float largestStep(const std::vector<float>& x) {
    float most = 0.f;
    for (std::size_t i = 1; i < x.size(); ++i) most = std::max(most, std::fabs(x[i] - x[i - 1]));
    return most;
}

}  // namespace

TEST_CASE("editing moves the right samples to the right places") {
    const std::vector<float> x = counting(10000);
    const Sound s = wholeSound(10000);
    CHECK(render(s, x) == x);
    CHECK(untouched(s));
    CHECK(soundFrames(s) == 10000);

    const auto cut = render(withoutPart(s, {2000, 5000}), x);
    REQUIRE(cut.size() == 7000);
    CHECK(cut[1000] == 1001.f);
    CHECK(cut[4000] == 7001.f);

    const auto quiet = render(withSilence(s, {2000, 5000}), x);
    REQUIRE(quiet.size() == 10000);
    CHECK(quiet[1000] == 1001.f);
    CHECK(quiet[2000] == 0.f);
    CHECK(quiet[4999] == 0.f);
    CHECK(quiet[6000] == 6001.f);

    const auto only = render(withOnly(s, {2000, 5000}), x);
    REQUIRE(only.size() == 10000);
    CHECK(only[1999] == 0.f);
    CHECK(only[3000] == 3001.f);
    CHECK(only[5000] == 0.f);

    const auto part = render(partOf(s, {2000, 5000}), x);
    REQUIRE(part.size() == 3000);
    CHECK(part[1000] == 3001.f);

    const auto back = render(withReversed(s, {2000, 5000}), x);
    REQUIRE(back.size() == 10000);
    CHECK(back[2000 + 1000] == 4000.f);
    CHECK(back[7000] == 7001.f);

    const auto later = render(shifted(s, 1500), x), earlier = render(shifted(s, -1500), x);
    REQUIRE(later.size() == 10000);
    REQUIRE(earlier.size() == 10000);
    CHECK(later[1000] == 0.f);
    CHECK(later[4000] == 2501.f);
    CHECK(earlier[4000] == 5501.f);
    CHECK(earlier[9000] == 0.f);

    const Sound copied = partOf(s, {1000, 2000});
    const auto pasted = render(withPasted(s, 6000, copied), x);
    REQUIRE(pasted.size() == 10000);
    CHECK(pasted[6500] == 1501.f);
    CHECK(pasted[5000] == 5001.f);
    CHECK(pasted[7500] == 7501.f);
    const auto longer = render(withPasted(s, 9500, copied), x);
    REQUIRE(longer.size() == 10500);
    CHECK(longer[10000] == 1501.f);
}

TEST_CASE("loudness and fades") {
    const std::vector<float> x(48000, 0.5f);
    const Sound s = wholeSound(48000);
    const auto loud = render(withGain(s, {10000, 20000}, 2.f), x);
    CHECK(loud[5000] == 0.5f);
    CHECK(loud[15000] == 1.f);
    CHECK(loud[25000] == 0.5f);
    CHECK(largestStep(loud) < 0.5f / kEdge * 1.1f);  // it glides, and never dips
    CHECK(*std::min_element(loud.begin(), loud.end()) >= 0.5f);

    const auto in = render(withFade(s, {0, 24000}, true), x), out = render(withFade(s, {24000, 48000}, false), x);
    CHECK(in[0] < 0.001f);
    CHECK(in[12000] == doctest::Approx(0.25f).epsilon(0.001));
    CHECK(in[30000] == 0.5f);
    CHECK(largestStep(in) < 0.0001f);
    CHECK(out[12000] == 0.5f);
    CHECK(out[36000] == doctest::Approx(0.25f).epsilon(0.001));
    CHECK(out[47999] < 0.001f);
    CHECK(largestStep(out) < 0.0001f);

    // Two fades over the same place multiply, also after a cut through the middle of them.
    const Sound twice = withFade(withFade(s, {0, 48000}, true), {0, 48000}, true);
    CHECK(render(twice, x)[24000] == doctest::Approx(0.125f).epsilon(0.001));
    CHECK(render(withoutPart(twice, {0, 12000}), x)[12000] == doctest::Approx(0.125f).epsilon(0.001));
    CHECK(render(withReversed(twice, {0, 48000}), x)[12000] == doctest::Approx(0.5f * 0.5625f).epsilon(0.001));
}

TEST_CASE("no edit clicks") {
    std::vector<float> x(48000);
    for (std::size_t i = 0; i < x.size(); ++i) x[i] = 0.8f * std::cos(0.02f * static_cast<float>(i));
    const Sound s = wholeSound(48000);
    const SoundRange r{10005, 20100};
    // The wave itself moves by 0.016 per sample, and a fade adds 0.8 in 96.
    const float most = 0.016f + 0.8f / kEdge * 1.1f;
    for (const Sound& e : {withoutPart(s, r), withSilence(s, r), withOnly(s, r), withReversed(s, r), withGain(s, r, 0.2f), withFade(s, r, true),
                           withFade(s, r, false), withPasted(s, 30011, partOf(s, r)), shifted(s, 5000), shifted(s, -5000)})
        CHECK(largestStep(render(e, x)) < most);
    const auto trimmed = render(partOf(s, r), x);
    CHECK(largestStep(trimmed) < most);
    CHECK(std::fabs(trimmed.front()) < 0.01f);
    CHECK(std::fabs(trimmed.back()) < 0.01f);
}

TEST_CASE("any number of edits stays sound: no place outside, the right length, the same in blocks of any size") {
    std::mt19937 random(11);
    std::vector<float> x(5000);
    for (float& v : x) v = static_cast<float>(random() % 2000) / 1000.f - 1.f;
    const auto place = [&](int64_t most) { return static_cast<int64_t>(random() % static_cast<uint32_t>(most + 1)); };
    for (int round = 0; round < 40; ++round) {
        Sound s = wholeSound(5000);
        for (int i = 0; i < 12; ++i) {
            const int64_t all = soundFrames(s), a = place(all) - 20, b = place(all) + 20;
            const SoundRange r{std::min(a, b), std::max(a, b)};
            const int64_t inside = std::min(r.to, all) - std::max<int64_t>(r.from, 0);
            Sound next = s;
            int64_t expected = all;
            switch (random() % 9) {
            case 0: if (inside < all) { next = withoutPart(s, r); expected = all - inside; } break;
            case 1: next = withSilence(s, r); break;
            case 2: next = withGain(s, r, 0.9f); break;
            case 3: next = withFade(s, r, random() % 2 == 0); break;
            case 4: next = withReversed(s, r); break;
            case 5: next = withOnly(s, r); break;
            case 6: { const Sound part = partOf(s, r); const int64_t at = place(all); next = withPasted(s, at, part); expected = std::max(all, at + inside); break; }
            case 7: next = shifted(s, place(400) - 200); break;
            default: next = withReversed(withReversed(s, r), r); CHECK(next.pieces.size() <= s.pieces.size() + 2); break;
            }
            REQUIRE(soundFrames(next) == expected);
            for (const SoundPiece& p : next.pieces) {
                REQUIRE(p.frames > 0);
                REQUIRE((p.silent || (p.at >= 0 && p.at + p.frames <= 5000)));
            }
            s = std::move(next);
        }
        const auto once = render(s, x);
        CHECK(render(s, x, 37) == once);
        // What the picture shows is never less than what is heard.
        const auto peak = [&](int64_t from, int64_t to) {
            float most = 0.f;
            for (int64_t i = from; i < to; ++i) most = std::max(most, std::fabs(x[static_cast<std::size_t>(i)]));
            return most;
        };
        float heard = 0.f;
        for (const float v : once) heard = std::max(heard, std::fabs(v));
        CHECK(soundPeak(s, {0, soundFrames(s)}, peak) >= heard - 1.0e-4f);
    }
}

TEST_CASE("edits can be undone and done again") {
    EditHistory h = newHistory(1000);
    CHECK_FALSE(h.canUndo());
    h = withVersion(h, h.sound());
    CHECK_FALSE(h.canUndo());  // nothing changed
    const Sound cut = withoutPart(h.sound(), {100, 200});
    h = withVersion(h, cut);
    h = withVersion(h, withoutPart(h.sound(), {100, 200}));
    CHECK(soundFrames(h.sound()) == 800);
    h = undone(h);
    CHECK(h.sound() == cut);
    CHECK(h.canRedo());
    CHECK(soundFrames(redone(h).sound()) == 800);
    h = undone(undone(h));
    CHECK(untouched(h.sound()));
    h = withVersion(h, withSilence(h.sound(), {0, 10}));
    CHECK_FALSE(h.canRedo());
}

TEST_CASE("an edited take is as long as before and leaves the old one alone") {
    Take take("a", 48000, 48000.f, 120.f);
    for (int i = 0; i < 48000; ++i) take.put(i, 0.5f);
    const Sound s = wholeSound(48000);
    const TakePtr cut = editedTake(take, withLength(withoutPart(s, {0, 24000}), 48000), "b");
    CHECK(cut->id() == "b");
    CHECK(cut->frames() == 48000);
    CHECK(cut->bpm() == 120.f);
    CHECK_FALSE(cut->open());
    CHECK(cut->at(12000) == 0.5f);
    CHECK(cut->at(30000) == 0.f);
    CHECK(cut->peak(0.0, 0.25) == 0.5f);
    CHECK(cut->peak(0.75, 1.0) == 0.f);
    CHECK(take.at(30000) == 0.5f);

    TakeSlots slots;
    const auto first = std::make_shared<Take>("1", 10, 48000.f, 120.f), sung = std::make_shared<Take>("2", 10, 48000.f, 120.f);
    slots.set(0, first);
    slots.set(0, sung);
    slots.swapIn(0, cut);
    slots.swapIn(0, std::make_shared<Take>("3", 10, 48000.f, 120.f));
    slots.bringBack(0);
    CHECK(slots.get(0) == first);  // the take before, and not a step of the editing
}
