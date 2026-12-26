// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/layout.h"

#include <algorithm>
#include <cmath>

namespace synth {
namespace {

// Card sizes of the signal flow, in ems.
constexpr float kNoiseH = cardHeight(1, 3.f, 0);
constexpr float kOscH = cardHeight(1, 3.f, 1);
constexpr float kLevelH = cardHeight(0, 0, 1);
constexpr float kFilterH = 2 * em::kPad + em::kKnobH + 0.2f;
constexpr float kFrameTop = 2.4f;  // room for the filter group's title and Vel control
constexpr float kFramePad = 0.6f;
constexpr float kFilterBlockH = kFrameTop + 3 * kFilterH + 2 * em::kCardGap + kFramePad;
constexpr float kChainH = 2 * em::kPad + em::kRow + 10 * 2.05f;
constexpr float kModulatorH = cardHeight(1, em::kGraphMin, 1);

constexpr float kSourceW = 14.6f, kLevelW = 2 * em::kPad + 2 * em::kKnobW, kFilterW = 21.f, kChainW = 17.5f;
constexpr float kLfo2W = 2 * em::kPad + 3 * em::kKnobW, kEnvelopeW = 2 * em::kPad + 5 * em::kKnobW;
constexpr float kArrowGap = 2.f;
constexpr float kDiagramW = kSourceW + 2 * kLevelW + kFilterW + kChainW + 4 * kArrowGap;

SoundLayout diagram(float width, float px) {
    // Spare width goes mostly to the cards, so that the graphs grow with the window.
    const float spare = std::max(0.f, width / px - kDiagramW);
    const float gap = (kArrowGap + spare * 0.06f) * px;
    const float grow = 1.f + spare * 0.76f / (kDiagramW - 4 * kArrowGap);
    const float sourceW = kSourceW * grow * px, levelW = kLevelW * grow * px, filterW = kFilterW * grow * px,
                chainW = kChainW * grow * px;
    const float cardGap = em::kCardGap * px;

    SoundLayout s;
    s.diagram = true;
    const float mainH = std::max({kNoiseH + em::kCardGap + kOscH, kFilterBlockH, kChainH}) * px;
    const float filterX = sourceW + gap + levelW + gap;
    const float ampX = filterX + filterW + gap;
    const float chainX = ampX + levelW + gap;

    s.noise = {0, 0, sourceW, kNoiseH * px};
    s.oscillator = {0, s.noise.bottom() + cardGap, sourceW, mainH - s.noise.bottom() - cardGap};
    s.mixer = {sourceW + gap, (mainH - kLevelH * px) / 2, levelW, kLevelH * px};
    s.filterFrame = {filterX, 0, filterW, mainH};
    const float pad = kFramePad * px;
    const float filterH = (mainH - kFrameTop * px - pad - 2 * cardGap) / 3;
    for (int i = 0; i < 3; ++i)
        s.filters[static_cast<std::size_t>(i)] = {filterX + pad, kFrameTop * px + static_cast<float>(i) * (filterH + cardGap),
                                                  filterW - 2 * pad, filterH};
    s.amp = {ampX, s.mixer.y, levelW, kLevelH * px};
    s.chain = {chainX, 0, chainW, mainH};

    const float modY = mainH + (kArrowGap + 0.2f) * px, modH = kModulatorH * px;
    s.lfo1 = {0, modY, sourceW, modH};
    const float envelopeW = std::max(kEnvelopeW * px, levelW * 1.9f);
    s.envelope = {s.amp.right() - envelopeW, modY, envelopeW, modH};
    s.lfo2 = {s.mixer.x, modY, s.envelope.x - cardGap - s.mixer.x, modH};
    s.output = {chainX, modY, chainW, modH};
    s.height = modY + modH;
    return s;
}

SoundLayout wrapped(float width, float px) {
    SoundLayout s;
    float y = 0;
    const auto place = [&](std::vector<Cell> cells) {
        std::vector<Box> boxes = flowCards(cells, width, px);
        for (Box& b : boxes) b.y += y;
        y = bottomOf(boxes) + em::kCardGap * px;
        return boxes;
    };
    const auto sources = place({{kSourceW, kOscH}, {kSourceW, kNoiseH}, {kLevelW, kLevelH}, {kLevelW, kLevelH}});
    s.oscillator = sources[0];
    s.noise = sources[1];
    s.mixer = sources[2];
    s.amp = sources[3];

    const float frameTop = y, pad = kFramePad * px;
    std::vector<Box> filters = flowCards(std::vector<Cell>(3, {kFilterW - 2 * kFramePad, kFilterH}), width - 2 * pad, px);
    for (std::size_t i = 0; i < 3; ++i) {
        filters[i].x += pad;
        filters[i].y += frameTop + kFrameTop * px;
        s.filters[i] = filters[i];
    }
    s.filterFrame = {0, frameTop, width, bottomOf(filters) + pad - frameTop};
    y = s.filterFrame.bottom() + em::kCardGap * px;

    const auto modulators = place({{kSourceW, kModulatorH}, {kLfo2W, kModulatorH}, {kEnvelopeW, kModulatorH}});
    s.lfo1 = modulators[0];
    s.lfo2 = modulators[1];
    s.envelope = modulators[2];
    const auto end = place({{kChainW, kChainH}, {kChainW, kModulatorH}});
    s.chain = end[0];
    s.output = end[1];
    s.height = y - em::kCardGap * px;
    return s;
}

}  // namespace

int knobRows(int knobs, float cardWidth) {
    // The small tolerance keeps a width that fits exactly from wrapping after rounding.
    const int perRow = std::max(1, static_cast<int>((cardWidth - 2 * em::kPad) / em::kKnobW + 0.01f));
    return (knobs + perRow - 1) / perRow;
}

std::vector<Box> flowCards(std::span<const Cell> cells, float width, float px) {
    const float gap = em::kCardGap * px;
    std::vector<Box> out;
    float y = 0;
    for (std::size_t first = 0; first < cells.size();) {
        std::size_t last = first;
        float used = 0, tallest = 0;
        while (last < cells.size()) {
            const float w = cells[last].minWidth * px;
            const float need = used + w + (last > first ? gap : 0);
            if (last > first && need > width + 0.5f) break;
            used = need;
            tallest = std::max(tallest, cells[last].height * px);
            ++last;
        }
        const float gaps = gap * static_cast<float>(last - first - 1);
        const float stretch = (width - gaps) / (used - gaps);
        float x = 0;
        for (std::size_t i = first; i < last; ++i) {
            const float w = cells[i].minWidth * px * stretch;
            out.push_back({x, y, w, tallest});
            x += w + gap;
        }
        y += tallest + gap;
        first = last;
    }
    return out;
}

float bottomOf(std::span<const Box> boxes) {
    float b = 0;
    for (const Box& box : boxes) b = std::max(b, box.bottom());
    return b;
}

SoundLayout soundLayout(float width, float px) {
    return width / px >= kDiagramW ? diagram(width, px) : wrapped(width, px);
}

SoundLayout micLayout(float width, float px) {
    SoundLayout s = soundLayout(width, px);
    const Box none{};
    const float cardGap = em::kCardGap * px;
    if (s.diagram) {
        s.noise = {0, 0, s.mixer.right(), s.filterFrame.h};
        s.oscillator = {0, s.lfo2.y, s.mixer.right(), s.lfo2.h};
        s.lfo2 = {s.filterFrame.x, s.lfo2.y, s.amp.right() - s.filterFrame.x, s.lfo2.h};
    } else {
        const std::array<Cell, 3> top{Cell{std::min(30.f, width / px), 15.f}, Cell{kSourceW, 8.f}, Cell{kLevelW, kLevelH}};
        const std::vector<Box> first = flowCards(top, width, px);
        const float down = bottomOf(first) + cardGap - s.filterFrame.y;
        s.noise = first[0];
        s.oscillator = first[1];
        s.amp = first[2];
        s.filterFrame.y += down;
        for (Box& f : s.filters) f.y += down;
        const std::array<Cell, 3> rest{Cell{kLfo2W, kModulatorH}, Cell{kChainW, kChainH}, Cell{kChainW, kModulatorH}};
        std::vector<Box> last = flowCards(rest, width, px);
        for (Box& b : last) b.y += s.filterFrame.bottom() + cardGap;
        s.lfo2 = last[0];
        s.chain = last[1];
        s.output = last[2];
        s.height = bottomOf(last);
    }
    s.mixer = s.lfo1 = s.envelope = none;
    return s;
}

NotesLayout notesLayout(float width, float px, int steps, int rows) {
    constexpr float arpW = 28.f, seqW = 42.f;
    const float gap = em::kCardGap * px;
    const bool side = width >= (arpW + seqW + em::kCardGap) * px;
    const float seqWidth = side ? width - arpW * px - gap : width;
    NotesLayout n;
    n.stepColumns = seqWidth >= 38.f * px ? 16 : 8;
    const int lines = (std::clamp(steps, 1, 32) + n.stepColumns - 1) / n.stepColumns;
    const int settingRows = seqWidth >= 38.f * px ? 1 : 2;
    const float seqH = (cardHeight(settingRows + settingRows, 0, 0) + stepGridHeight(lines, rows) + kStepGap + em::kGap) * px;
    const float arpH = cardHeight(width < 25.f * px ? 2 : 1, 0, 1) * px;
    if (side) {
        const float h = std::max(arpH, seqH);
        n.arpeggiator = {0, 0, arpW * px, h};
        n.sequencer = {arpW * px + gap, 0, seqWidth, h};
    } else {
        n.arpeggiator = {0, 0, width, arpH};
        n.sequencer = {0, arpH + gap, width, seqH};
    }
    n.height = std::max(n.arpeggiator.bottom(), n.sequencer.bottom());
    return n;
}

}  // namespace synth
