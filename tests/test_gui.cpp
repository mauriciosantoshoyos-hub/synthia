// SPDX-License-Identifier: GPL-3.0-or-later
// The parts of the panel that need no window.
#include "core/param_text.h"
#include "doctest.h"
#include "gui/analysis.h"
#include "gui/icons.h"
#include "gui/layout.h"
#include "gui/theme.h"
#include "helpers.h"
#include "imgui_internal.h"

using namespace synth;
using namespace test;

namespace {
bool overlap(const Box& a, const Box& b) {
    constexpr float slack = 0.5f;
    return a.x + slack < b.right() && b.x + slack < a.right() && a.y + slack < b.bottom() && b.y + slack < a.bottom();
}
void checkBoxes(const std::vector<Box>& boxes, float width, float height) {
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        CHECK(boxes[i].w > 0);
        CHECK(boxes[i].h > 0);
        CHECK(boxes[i].x >= 0);
        CHECK(boxes[i].right() <= width + 1);
        CHECK(boxes[i].bottom() <= height + 1);
        for (std::size_t j = i + 1; j < boxes.size(); ++j) CHECK_FALSE(overlap(boxes[i], boxes[j]));
    }
}
const ParamInfo kCutoff{"c", "Cutoff", 20, 20000, 2400, "Hz", ParamCurve::Log};
const ParamInfo kPercent{"p", "Mix", 0, 1, 0, "%"};
const ParamInfo kTime{"t", "Attack", 0.001f, 5, 0.01f, "s", ParamCurve::Log};
const ParamInfo kGain{"g", "Gain", -12, 12, 0, "dB"};
}  // namespace

TEST_CASE("cards never overlap or leave the window, at any width and font size") {
    for (const float px : {8.f, 13.f, 16.f, 24.f, 32.f, 64.f}) {
        for (float width = 24 * px; width < 260 * px; width += 3.7f * px) {
            CAPTURE(px);
            CAPTURE(width);
            const SoundLayout s = soundLayout(width, px);
            checkBoxes(s.cards(), width, s.height);
            for (const Box& f : s.filters) {
                CHECK(f.x >= s.filterFrame.x);
                CHECK(f.right() <= s.filterFrame.right() + 1);
                CHECK(f.bottom() <= s.filterFrame.bottom() + 1);
            }
            CHECK(s.envelope.w >= (2 * em::kPad + 5 * em::kKnobW) * px - 1);  // five knobs in one row
            const NotesLayout n = notesLayout(width, px, 32, 5);
            checkBoxes({n.arpeggiator, n.sequencer}, width, n.height);
        }
    }
}

TEST_CASE("the layout scales in proportion to the font") {
    const SoundLayout a = soundLayout(1600, 16), b = soundLayout(3200, 32);
    CHECK(a.diagram);
    CHECK(b.diagram);
    CHECK(b.height == doctest::Approx(2 * a.height).epsilon(0.001));
    CHECK_FALSE(soundLayout(900, 16).diagram);
}

TEST_CASE("knob rows") {
    CHECK(knobRows(5, 2 * em::kPad + 5 * em::kKnobW) == 1);
    CHECK(knobRows(6, 2 * em::kPad + 5 * em::kKnobW) == 2);
    CHECK(knobRows(3, 1.f) == 3);
}

TEST_CASE("both themes are easy to read") {
    for (const bool dark : {true, false}) {
        const Theme t = makeTheme(dark);
        CAPTURE(dark);
        for (const ImVec4& back : {t.background, t.bar, t.control, t.graph}) {
            CHECK(contrastRatio(t.text, back) >= 7.f);
            CHECK(contrastRatio(t.muted, back) >= 4.5f);
        }
        CHECK(contrastRatio(t.onAccent, t.accent) >= 4.5f);
        CHECK(contrastRatio(t.onDanger, t.danger) >= 4.5f);
        CHECK(contrastRatio(t.onRecord, t.record) >= 4.5f);
        CHECK(contrastRatio(t.record, t.graph) >= 3.f);
        CHECK(contrastRatio(t.onModulation, t.modulation) >= 4.5f);
        CHECK(contrastRatio(t.signal, t.graph) >= 3.f);
        CHECK(contrastRatio(t.modulation, t.graph) >= 3.f);
        CHECK(contrastRatio(t.signal, t.background) >= 3.f);
        CHECK(contrastRatio(t.modulation, t.background) >= 3.f);
        for (const CardColors& c : t.cards) {
            CHECK(contrastRatio(t.text, c.fill) >= 7.f);
            CHECK(contrastRatio(t.muted, c.fill) >= 4.5f);
            CHECK(contrastRatio(c.title, c.fill) >= 4.5f);
        }
    }
}

TEST_CASE("values read naturally") {
    CHECK(paramText(kCutoff, 440.f) == "440 Hz");
    CHECK(paramText(kCutoff, 2400.f) == "2.40 kHz");
    CHECK(paramText(kCutoff, 12000.f) == "12.0 kHz");
    CHECK(paramText(kPercent, 0.8f) == "80%");
    CHECK(paramText(kTime, 0.012f) == "12 ms");
    CHECK(paramText(kTime, 1.5f) == "1.50 s");
    CHECK(paramText(kGain, 3.f) == "+3.0 dB");
    CHECK(paramText(kGain, -3.f) == "\u22123.0 dB");
    CHECK(paramText(kGain, -0.001f) == "0.0 dB");
    CHECK(decibelText(-60.f) == "\u2212\u221E dB");
    CHECK(noteName(60) == "C4");
    CHECK(noteName(61) == "C#4");
    CHECK(noteName(0) == "C\u22121");
}

TEST_CASE("typed values are understood") {
    CHECK(parseParamText(kCutoff, "2.4k", 500.f) == 2400.f);
    CHECK(parseParamText(kCutoff, "2.4 kHz", 500.f) == 2400.f);
    CHECK(parseParamText(kCutoff, "500", 500.f) == 500.f);
    CHECK(parseParamText(kCutoff, "99999999", 500.f) == 20000.f);
    CHECK(*parseParamText(kPercent, "35%", 0.5f) == doctest::Approx(0.35f));
    CHECK(*parseParamText(kPercent, "35", 0.5f) == doctest::Approx(0.35f));
    CHECK(*parseParamText(kTime, "250 ms", 0.012f) == doctest::Approx(0.25f));
    CHECK(*parseParamText(kTime, "1.5s", 0.012f) == doctest::Approx(1.5f));
    CHECK(*parseParamText(kTime, "250", 0.012f) == doctest::Approx(0.25f));
    // A bare number means the unit on display, unless only the other unit makes sense.
    CHECK(*parseParamText(kTime, "5", 0.012f) == doctest::Approx(0.005f));
    CHECK(*parseParamText(kTime, "2", 1.5f) == doctest::Approx(2.f));
    CHECK(*parseParamText(kTime, "0.5", 0.012f) == doctest::Approx(0.5f));
    CHECK(*parseParamText(kCutoff, "3", 2400.f) == doctest::Approx(3000.f));
    CHECK(*parseParamText(kCutoff, "800", 2400.f) == doctest::Approx(800.f));
    CHECK(*parseParamText(kTime, "1,5 s", 0.012f) == doctest::Approx(1.5f));
    for (const char* silence : {"-inf", "\u2212\u221E", "\u2212\u221E dB"}) CHECK(parseParamText(kGain, silence, 0.f) == kGain.min);
    CHECK_FALSE(parseParamText(kGain, "nan", 0.f));
    CHECK(parseParamText(kGain, "\u22126", 0.f) == -6.f);
    CHECK_FALSE(parseParamText(kGain, "loud", 0.f));
    CHECK_FALSE(parseParamText(kGain, "", 0.f));
}

TEST_CASE("the text shown for a value can be typed back in") {
    auto e = makeEngine();
    e->tracks().track(0).forEachGroup([](const char*, ParamOwner& m) {
        for (int i = 0; i < m.paramCount(); ++i) {
            const ParamInfo& p = m.paramInfo(i);
            for (const float t : {0.f, 0.21f, 0.5f, 0.83f, 1.f}) {
                const float v = knobToParam(p, t);
                CAPTURE(std::string(p.id));
                CAPTURE(paramText(p, v));
                const auto back = parseParamText(p, paramText(p, v), p.min);
                REQUIRE(back);
                CHECK(std::fabs(paramToKnob(p, *back) - paramToKnob(p, v)) < 0.03f);
            }
        }
    });
}

TEST_CASE("the scope starts on a rising edge") {
    const auto x = sine(300.f, 4096);
    const auto w = scopeWindow(x, 1024);
    REQUIRE(w.size() == 1024);
    CHECK(w[0] >= 0.f);
    CHECK(w[0] < 0.05f);
    CHECK(w[10] > w[0]);
    CHECK(scopeWindow(std::vector<float>(10, 1.f), 64).size() == 64);
}

TEST_CASE("the spectrum finds a tone at its level") {
    const auto db = spectrumDb(sine(1000.f, 4096, 0.5f), kRate, 30, 20.f, 20000.f);
    const auto top = std::max_element(db.begin(), db.end());
    CHECK(std::abs(static_cast<float>(top - db.begin()) - 30 * logUnlerp(20.f, 20000.f, 1000.f)) <= 1.f);
    CHECK(*top == doctest::Approx(-6.f).epsilon(0.2));
    CHECK(spectrumDb({}, kRate, 8, 20.f, 20000.f).size() == 8);
}

TEST_CASE("a word has the same sign everywhere, and every sign can be drawn") {
    CHECK(ui::iconFor("Save Project") == ui::Icon::Save);
    CHECK(ui::iconFor("Clear##steps") == ui::Icon::Trash);
    CHECK(ui::iconFor("Undo###clear") == ui::Icon::Undo);
    CHECK(ui::iconFor("▶ Play##all") == ui::Icon::None);
    CHECK(ui::iconFor("Saw") == ui::Icon::None);
    CHECK(ui::iconFor("") == ui::Icon::None);

    ImGui::CreateContext();
    ImGui::GetDrawListSharedData()->SetCircleTessellationMaxError(0.3f);  // a first frame would do this
    ImDrawList drawing(ImGui::GetDrawListSharedData());
    for (int i = 1; i < static_cast<int>(ui::Icon::Count); ++i) {
        CAPTURE(i);
        for (const float size : {8.f, 16.f, 60.f}) {
            drawing._ResetForNewFrame();
            drawing.PushTextureID(0);
            drawing.PushClipRect(ImVec2(0, 0), ImVec2(200, 200));
            ui::drawIcon(&drawing, static_cast<ui::Icon>(i), ImVec2(100, 100), size, IM_COL32_WHITE);
            REQUIRE(drawing.VtxBuffer.Size > 0);
            for (const ImDrawVert& v : drawing.VtxBuffer) {
                // Nothing reaches into the text next to it.
                CHECK(std::fabs(v.pos.x - 100.f) <= 0.5f * size + 3.f);
                CHECK(std::fabs(v.pos.y - 100.f) <= 0.5f * size + 3.f);
            }
        }
    }
    drawing._ClearFreeMemory();
    ImGui::DestroyContext();
}
