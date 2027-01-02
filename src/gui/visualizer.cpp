// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/visualizer.h"

#include "core/param_text.h"
#include "gui/mix_picture.h"
#include "gui/tracks.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace synth::ui {
namespace {

// Heights in ems.
constexpr float kPlotH = 13.f, kAxisH = 1.4f, kCellH = 2.7f, kWaveH = 11.f;
constexpr float kShownDb = 62.f, kHeadroomDb = 16.f;  // of the plot, and above the usual level

const char* wordFor(Coverage c) {
    switch (c) {
        case Coverage::Fine: return "fine";
        case Coverage::Quiet: return "quiet";
        case Coverage::Empty: return "empty";
        case Coverage::Strong: return "strong";
    }
    return "";
}

std::string hertzText(float hz) {
    const auto rounded = [](float x) { return std::to_string(std::lround(x)); };
    if (hz < 1000.f) return rounded(hz < 100.f ? hz : 5.f * std::round(hz / 5.f)) + " Hz";
    const long tenths = std::lround(hz / 100.f);
    return std::to_string(tenths / 10) + (tenths % 10 && tenths < 100 ? "." + std::to_string(tenths % 10) : "") + " kHz";
}

/// How a part of the mix is called.
std::string partName(AudioEngine& engine, const PresetStore& presets, int part) {
    if (part == MixPicture::kTape) return "The recording";
    return "Track " + std::to_string(part + 1) + " (" + presets.shownName(engine, part) + ")";
}

/// The parts with the largest shares, one per line.
std::string sharesText(AudioEngine& engine, const PresetStore& presets, const std::array<float, MixPicture::kParts>& shares) {
    std::array<int, MixPicture::kParts> order{};
    for (int i = 0; i < MixPicture::kParts; ++i) order[static_cast<std::size_t>(i)] = i;
    const auto of = [&](int part) { return shares[static_cast<std::size_t>(part)]; };
    std::sort(order.begin(), order.end(), [&](int a, int b) { return of(a) > of(b); });
    std::string out;
    for (const int part : order)
        if (of(part) >= 0.05f) out += "\n" + partName(engine, presets, part) + ": " + std::to_string(std::lround(100.f * of(part))) + "%";
    return out;
}

// --- Waveforms -------------------------------------------------------------------------------------

/// One lane from left (old) to right (now), mirrored around its middle.
template <typename Up, typename Down>
void lane(const Style& s, ImVec2 a, ImVec2 b, const std::deque<MixPicture::Column>& columns, ImU32 ink, float scale, Up up, Down down) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, packColor(s.theme.graph), 0.25f * s.px);
    const float middle = (a.y + b.y) * 0.5f, half = (b.y - a.y) * 0.5f - 1.f;
    dl->AddLine(ImVec2(a.x, middle), ImVec2(b.x, middle), packColor(s.theme.graphGrid));
    if (columns.empty()) return;
    const float step = (b.x - a.x) / static_cast<float>(MixPicture::kColumns);
    const int pixels = static_cast<int>(b.x - a.x);
    const float from = b.x - step * static_cast<float>(columns.size());
    // One line per pixel, with the loudest of the columns that share it.
    for (int x = std::max(0, static_cast<int>(from - a.x)); x < pixels; ++x) {
        const auto columnAt = [&](int pixel) { return static_cast<std::ptrdiff_t>((a.x + static_cast<float>(pixel) - from) / step); };
        const std::ptrdiff_t last = static_cast<std::ptrdiff_t>(columns.size()) - 1;
        const std::ptrdiff_t first = std::clamp<std::ptrdiff_t>(columnAt(x), 0, last), end = std::clamp<std::ptrdiff_t>(columnAt(x + 1), first + 1, last + 1);
        float high = 0.f, low = 0.f;
        for (std::ptrdiff_t c = first; c < end; ++c) {
            high = std::max(high, up(columns[static_cast<std::size_t>(c)]));
            low = std::max(low, down(columns[static_cast<std::size_t>(c)]));
        }
        const float left = a.x + static_cast<float>(x);
        dl->AddRectFilled(ImVec2(left, middle - 0.5f - half * std::min(1.f, scale * high)), ImVec2(left + 1.f, middle + 0.5f + half * std::min(1.f, scale * low)), ink);
    }
}

/// A box with a check mark in the color of a lane, and its name. Clicking either one turns the sound on or off.
/// @param heard Whether it sounds. A track that is on may be silent because of a solo.
/// @return Whether it was clicked.
bool laneSwitch(const Style& s, ImVec2 p, ImVec2 size, bool on, bool heard, ImU32 ink, const std::string& number, const std::string& name) {
    ImGui::SetCursorScreenPos(p);
    const bool clicked = ImGui::InvisibleButton("switch", size);
    const bool hot = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float side = std::min(size.y, 1.25f * s.px), y = p.y + (size.y - side) * 0.5f, line = std::max(1.f, 0.1f * s.px);
    const ImVec2 a(p.x + 0.1f * s.px, y), b(a.x + side, y + side);
    if (on) {
        dl->AddRectFilled(a, b, ink, 0.25f * s.px);
        const std::array<ImVec2, 3> check{ImVec2(a.x + 0.24f * side, a.y + 0.52f * side), ImVec2(a.x + 0.43f * side, a.y + 0.71f * side), ImVec2(a.x + 0.77f * side, a.y + 0.3f * side)};
        dl->AddPolyline(check.data(), 3, packColor(s.theme.graph), 0, std::max(1.5f, 0.15f * s.px));
    }
    if (!on || hot) dl->AddRect(a, b, hot ? packColor(s.theme.text) : ink, 0.25f * s.px, 0, line);
    const float x = b.x + 0.4f * s.px, numberW = number.empty() ? 0.f : (number.size() > 1 ? 1.4f : 0.9f) * s.px;
    const ImU32 text = packColor(heard ? s.theme.text : s.theme.muted);
    textAt(s.bold, ImVec2(x, p.y + (size.y - s.bold->FontSize) * 0.5f), numberW, 0.f, text, number);
    textAt(s.small, ImVec2(x + numberW, p.y + (size.y - s.small->FontSize) * 0.5f), p.x + size.x - x - numberW - 0.2f * s.px, 0.f, text, name);
    return clicked;
}

/// The mix on top, and below it what each track puts into it. What can't be heard isn't drawn.
void waveforms(const Style& s, PanelState& state, AudioEngine& engine, const PresetStore& presets, ImVec2 size) {
    const MixPicture& picture = state.mixPicture;
    const std::deque<MixPicture::Column>& columns = picture.columns();
    const int count = engine.tracks().trackCount();
    const float gap = 0.2f * s.px, labelW = std::min(8.5f * s.px, size.x * 0.35f);
    const float mixH = count > 8 ? 5.f * s.px : size.y * (count > 4 ? 0.3f : 0.4f);
    const float laneH = std::min((size.y - mixH) / static_cast<float>(count) - gap, 2.6f * s.px);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float x = o.x + labelW, right = o.x + size.x;
    static const std::deque<MixPicture::Column> nothing;
    ImGui::PushID("full mix");
    if (laneSwitch(s, o, ImVec2(labelW, mixH), !engine.muted(), !engine.muted(), packColor(s.theme.text), "", "Full mix")) engine.setMuted(!engine.muted());
    hint(engine.muted() ? "Everything is muted. Click to hear and see it again." : "Click to mute everything. A recording still gets the full mix.");
    mappable(s, "master.mute");
    explain(s, "visual.switch");
    ImGui::PopID();
    lane(s, ImVec2(x, o.y), ImVec2(right, o.y + mixH), engine.muted() ? nothing : columns, packColor(s.theme.text, 0.8f), 1.f, [](const auto& c) { return c.mix[0]; }, [](const auto& c) { return c.mix[1]; });
    ImGui::SetCursorScreenPos(ImVec2(x, o.y));
    ImGui::Dummy(ImVec2(right - x, mixH));
    hint("The last " + std::to_string(static_cast<int>(MixPicture::kSeconds)) + " seconds: left above the line, right below it. Where it touches the edges, the limiter turns the mix down.");
    explain(s, "visual.wave");

    // All tracks at the same scale, so that they can be compared.
    float loudest = 0.05f;
    for (const MixPicture::Column& c : columns)
        for (int v = 0; v < count; ++v)
            if (picture.audible(v)) loudest = std::max(loudest, c.tracks[static_cast<std::size_t>(v)]);
    FinalMixer& mix = engine.tracks().mixer();
    for (int v = 0; v < count; ++v) {
        const float y = o.y + mixH + gap + static_cast<float>(v) * (laneH + gap);
        const ImU32 ink = packColor(trackColor(s, engine, v));
        const std::string number = std::to_string(v + 1), name = presets.shownName(engine, v);
        const bool muted = mix.muted(v), heard = picture.audible(v);
        ImGui::PushID(v);
        if (laneSwitch(s, ImVec2(o.x, y), ImVec2(labelW, laneH), !muted, heard, ink, number, name)) mix.setMuted(v, !muted);
        hint(muted ? "Track " + number + " (" + name + ") is muted. Click to hear and see it again."
                   : std::string(heard || engine.muted() ? "" : "Silent, because another track has its solo on.\n") + "Click to mute track " + number + " (" + name + "). It leaves the picture too.");
        mappable(s, "voice" + number + ".mixer.mute");
        explain(s, "visual.switch");
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        if (ImGui::InvisibleButton("lane", ImVec2(right - x, laneH))) engine.tracks().setSelected(v);
        hint("What track " + number + " (" + name + ") puts into the mix. Click to select it.");
        explain(s, "visual.wave");
        ImGui::PopID();
        const std::size_t k = static_cast<std::size_t>(v);
        const auto level = [k](const MixPicture::Column& c) { return c.tracks[k]; };
        lane(s, ImVec2(x, y), ImVec2(right, y + laneH), heard ? columns : nothing, ink, 1.f / loudest, level, level);
    }
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(size);
}

// --- Frequencies -----------------------------------------------------------------------------------

/// Where things are in the plot.
struct Plot {
    ImVec2 a, b;
    float top;  // decibels at the upper edge
    float step() const { return (b.x - a.x) / static_cast<float>(kBands); }
    float x(float band) const { return a.x + step() * band; }
    float y(float db) const { return a.y + (b.y - a.y) * clampf((top - db) / kShownDb, 0.f, 1.f); }
};

/// The level that finished songs have, as a wide line.
void usualLine(const Style& s, const Plot& p, float offset, bool edges) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    std::array<ImVec2, kBands> high{}, low{};
    for (int b = 0; b < kBands; ++b) {
        const std::size_t i = static_cast<std::size_t>(b);
        const float x = p.x(static_cast<float>(b) + 0.5f), db = usualDb(b) + offset, spread = usualSpread(b);
        high[i] = ImVec2(x, p.y(db + spread));
        low[i] = ImVec2(x, p.y(db - spread));
    }
    if (edges) {
        const float line = std::max(1.f, 0.09f * s.px);
        dl->AddPolyline(high.data(), kBands, packColor(s.theme.text, 0.55f), 0, line);
        dl->AddPolyline(low.data(), kBands, packColor(s.theme.text, 0.55f), 0, line);
        return;
    }
    // Smoothed edges would show as stripes where the strips meet.
    const ImDrawListFlags flags = dl->Flags;
    dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
    for (std::size_t i = 1; i < kBands; ++i) dl->AddQuadFilled(high[i - 1], high[i], low[i], low[i - 1], packColor(s.theme.muted, 0.22f));
    dl->Flags = flags;
}

/// A bar for each band. Its height is the level, and its colors tell which tracks it comes from.
void bandBars(const Style& s, AudioEngine& engine, const MixPicture& picture, const Plot& p) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float space = std::max(1.f, 0.12f * s.px);
    for (int b = 0; b < kBands; ++b) {
        const float left = p.x(static_cast<float>(b)) + space * 0.5f, right = p.x(static_cast<float>(b + 1)) - space * 0.5f;
        const float top = p.y(picture.average()[static_cast<std::size_t>(b)]), height = p.b.y - top;
        float bottom = p.b.y;
        for (int part = 0; part < MixPicture::kParts && height >= 1.f; ++part) {
            const float h = height * picture.share(part, b);
            if (h < 0.5f) continue;
            const ImVec4 color = part == MixPicture::kTape ? s.theme.muted : trackColor(s, engine, part);
            dl->AddRectFilled(ImVec2(left, bottom - h), ImVec2(right, h > 3.f ? bottom - 1.f : bottom), packColor(color, 0.9f));
            bottom -= h;
        }
    }
}

/// Fill a rectangle with stripes. They run on from one rectangle to the next.
void stripes(const Style& s, ImVec2 a, ImVec2 b, float every) {
    a = ImVec2(std::floor(a.x), std::floor(a.y));  // or there would be a seam between two of them
    b = ImVec2(std::floor(b.x), std::floor(b.y));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float h = b.y - a.y, line = std::max(1.f, 0.07f * s.px);
    // Each line keeps x + y the same, and those are multiples of the distance.
    dl->PushClipRect(a, b, true);
    for (float sum = every * std::floor((a.x + a.y) / every); sum < b.x + b.y + every; sum += every)
        dl->AddLine(ImVec2(sum - b.y, b.y), ImVec2(sum - b.y + h, a.y), packColor(s.theme.text, 0.5f), line);
    dl->PopClipRect();
}

/// Mark what is missing up to the usual level. Without a color, because those stand for the tracks.
void gaps(const Style& s, const Bands& average, const Plot& p, float offset) {
    for (int b = 0; b < kBands; ++b) {
        const float wanted = usualDb(b) + offset - usualSpread(b), level = average[static_cast<std::size_t>(b)];
        if (level > wanted - 1.f) continue;
        stripes(s, ImVec2(p.x(static_cast<float>(b)), p.y(wanted)), ImVec2(p.x(static_cast<float>(b + 1)), p.y(level)), 0.5f * s.px);
    }
}

/// What the marks mean, in the upper right corner, where a mix never reaches.
void legend(const Style& s, const Plot& p) {
    const auto width = [&](const char* text) { return s.small->CalcTextSizeA(s.small->FontSize, FLT_MAX, 0.f, text).x; };
    struct Entry {
        const char* text;
        int kind;
    };
    constexpr std::array<Entry, 3> entries{{{"Finished songs", 0}, {"Gap", 1}, {"Right now", 2}}};
    const float box = 1.1f * s.px, gap = 0.35f * s.px;
    float all = 0.f;
    for (const Entry& e : entries) all += box + gap + width(e.text) + 2 * gap;
    float x = p.b.x - all;
    if (x < p.a.x) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float y = p.a.y + 0.35f * s.px, h = s.small->FontSize;
    for (const Entry& e : entries) {
        const ImVec2 a(x, y + 0.15f * h), b(x + box, y + 0.9f * h);
        if (e.kind == 0) {
            dl->AddRectFilled(a, b, packColor(s.theme.muted, 0.22f));
            dl->AddLine(a, ImVec2(b.x, a.y), packColor(s.theme.text, 0.55f));
            dl->AddLine(ImVec2(a.x, b.y), b, packColor(s.theme.text, 0.55f));
        } else if (e.kind == 1) {
            stripes(s, a, b, 0.35f * s.px);
        } else {
            dl->AddLine(ImVec2(a.x, (a.y + b.y) * 0.5f), ImVec2(b.x, (a.y + b.y) * 0.5f), packColor(s.theme.text), std::max(1.5f, 0.12f * s.px));
        }
        textAt(s.small, ImVec2(x + box + gap, y), width(e.text) + 1.f, 0.f, packColor(s.theme.text), e.text);
        x += box + gap + width(e.text) + 2 * gap;
    }
}

/// The names of the ranges, how full each is, and a click to read more.
void rangeCells(const Style& s, PanelState& state, const Balance& balance, const Plot& p) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float y = p.b.y + kAxisH * s.px;
    for (int i = 0; i < kRanges; ++i) {
        const std::size_t k = static_cast<std::size_t>(i);
        const ToneRange& r = toneRanges()[k];
        const float left = p.x(static_cast<float>(r.first)), right = p.x(static_cast<float>(r.last + 1)) - 0.15f * s.px, h = kCellH * s.px;
        ImGui::SetCursorScreenPos(ImVec2(left, y));
        if (ImGui::InvisibleButton(r.name, ImVec2(right - left, h))) state.toneRange = state.toneRange == i ? -1 : i;
        const bool chosen = state.toneRange == i, hot = ImGui::IsItemHovered();
        hint(chosen ? std::string("Click again to see the result for all ranges.") : std::string(r.name) + ": " + hertzText(bandHz(r.first)) + " to " + hertzText(bandHz(r.last)) + ".\n" + r.what + "\n\nClick to read more below.");
        explain(s, "visual.ranges");
        const Coverage c = balance.coverage[k];
        const bool fine = c == Coverage::Fine;
        dl->AddRectFilled(ImVec2(left, y), ImVec2(right, y + h), packColor(hot ? s.theme.controlHover : s.theme.control), 0.25f * s.px);
        if (balance.heard) dl->AddRectFilled(ImVec2(left, y), ImVec2(right, y + 0.2f * s.px), packColor(fine ? s.theme.modulation : s.theme.accent), 0.1f * s.px);
        if (chosen) dl->AddRect(ImVec2(left, y), ImVec2(right, y + h), packColor(s.theme.accent), 0.25f * s.px, 0, std::max(1.5f, 0.1f * s.px));
        const float pad = 0.05f * s.px;
        textAt(s.small, ImVec2(left + pad, y + 0.35f * s.px), right - left - 2 * pad, 0.5f, packColor(s.theme.text), r.name);
        if (balance.heard) textAt(s.small, ImVec2(left + pad, y + 1.4f * s.px), right - left - 2 * pad, 0.5f, packColor(fine ? s.theme.muted : s.theme.accent), wordFor(c));
    }
}

/// Tell about the band under the mouse.
void bandTip(const Style& s, AudioEngine& engine, const PresetStore& presets, const MixPicture& picture, const Plot& p) {
    if (s.help || s.mapping || !ImGui::IsItemHovered()) return;
    const int band = std::clamp(static_cast<int>((ImGui::GetMousePos().x - p.a.x) / p.step()), 0, kBands - 1);
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x(static_cast<float>(band)), p.a.y), ImVec2(p.x(static_cast<float>(band + 1)), p.b.y), packColor(s.theme.text, 0.1f));
    const int note = static_cast<int>(std::lround(69.f + 12.f * std::log2(bandHz(band) / 440.f)));
    std::string text = hertzText(bandHz(band)) + ", " + toneRanges()[static_cast<std::size_t>(rangeOf(band))].name;
    if (note >= 0 && note <= 108) text += ", around the note " + noteName(note);
    if (picture.balance().heard) {
        const long difference = std::lround(picture.average()[static_cast<std::size_t>(band)] - usualDb(band) - picture.balance().offsetDb);
        text += difference <= -40 ? "\nThere is nothing here."
                                  : "\n" + std::to_string(std::abs(difference)) + " dB " + (difference < 0 ? "softer" : "louder") + " than usual";
        std::array<float, MixPicture::kParts> shares{};
        for (int i = 0; i < MixPicture::kParts; ++i) shares[static_cast<std::size_t>(i)] = picture.share(i, band);
        if (difference > -40) text += "\n" + sharesText(engine, presets, shares);
    }
    ImGui::SetTooltip("%s", text.c_str());
}

void frequencies(const Style& s, PanelState& state, AudioEngine& engine, const PresetStore& presets, float width) {
    const MixPicture& picture = state.mixPicture;
    const Balance& balance = picture.balance();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    // Before there was any sound, the usual level is drawn where a mix of medium loudness would be.
    const float offset = balance.heard ? balance.offsetDb : -30.f;
    float& shown = state.shownOffset;
    if (!balance.heard || !state.mixHeard) shown = offset;
    shown += (offset - shown) * std::min(1.f, 6.f * ImGui::GetIO().DeltaTime);
    state.mixHeard = balance.heard;
    const Plot p{o, ImVec2(o.x + width, o.y + kPlotH * s.px), usualDb(7) + shown + kHeadroomDb};

    ImGui::InvisibleButton("frequencies", ImVec2(width, kPlotH * s.px));
    explain(s, "visual.spectrum");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p.a, p.b, packColor(s.theme.graph), 0.3f * s.px);
    for (float db = 12.f; db < kShownDb; db += 12.f) dl->AddLine(ImVec2(p.a.x, p.y(p.top - db)), ImVec2(p.b.x, p.y(p.top - db)), packColor(s.theme.graphGrid, 0.6f));
    for (const ToneRange& r : toneRanges())
        if (r.first > 0) dl->AddLine(ImVec2(p.x(static_cast<float>(r.first)), p.a.y), ImVec2(p.x(static_cast<float>(r.first)), p.b.y), packColor(s.theme.graphGrid), std::max(1.f, 0.08f * s.px));
    usualLine(s, p, shown, false);
    bandBars(s, engine, picture, p);
    if (balance.heard) gaps(s, picture.average(), p, shown);
    usualLine(s, p, shown, true);

    const float quick = std::min(1.f, 14.f * ImGui::GetIO().DeltaTime);
    std::array<ImVec2, kBands> line{};
    bool sounds = false;
    for (std::size_t b = 0; b < kBands; ++b) {
        state.shownNow[b] += (picture.now()[b] - state.shownNow[b]) * quick;
        sounds = sounds || state.shownNow[b] > p.top - kShownDb;
        line[b] = ImVec2(p.x(static_cast<float>(b) + 0.5f), p.y(state.shownNow[b]));
    }
    if (sounds) dl->AddPolyline(line.data(), kBands, packColor(s.theme.text), 0, std::max(1.5f, 0.12f * s.px));
    legend(s, p);
    bandTip(s, engine, presets, picture, p);

    struct Mark {
        int band;
        const char* text;
    };
    for (const Mark& m : {Mark{1, "25"}, Mark{4, "50"}, Mark{7, "100"}, Mark{10, "200"}, Mark{14, "500"}, Mark{17, "1k"}, Mark{20, "2k"}, Mark{24, "5k"}, Mark{27, "10k"}, Mark{30, "20k"}})
    {
        const float w = s.small->CalcTextSizeA(s.small->FontSize, FLT_MAX, 0.f, m.text).x;
        const float x = std::clamp(p.x(static_cast<float>(m.band) + 0.5f) - 0.5f * w, p.a.x, p.b.x - w);
        textAt(s.small, ImVec2(x, p.b.y + 0.2f * s.px), w + 1.f, 0.f, packColor(s.theme.muted), m.text);
    }
    rangeCells(s, state, balance, p);
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(width, (kPlotH + kAxisH + kCellH) * s.px));
}

/// The result in words: about everything, or about the range that was clicked.
void advice(const Style& s, PanelState& state, AudioEngine& engine, const PresetStore& presets) {
    const MixPicture& picture = state.mixPicture;
    const Balance& balance = picture.balance();
    ImGui::PushTextWrapPos(0.f);
    if (state.toneRange < 0 || state.toneRange >= kRanges) {
        // Without this, one would look for the reason in vain.
        const FinalMixer& mix = engine.tracks().mixer();
        bool all = true;
        for (int v = 0; v < engine.tracks().trackCount(); ++v) all = all && mix.muted(v);
        ImGui::TextUnformatted(engine.muted() ? "The full mix is off. Click its box to hear and see it again."
                               : all && !balance.heard ? "All tracks are off. Click the box of one to hear and see it again."
                                                       : balanceText(balance).c_str());
        ImGui::PopTextWrapPos();
        return;
    }
    const std::size_t k = static_cast<std::size_t>(state.toneRange);
    const ToneRange& r = toneRanges()[k];
    ImGui::PushFont(s.bold);
    ImGui::TextUnformatted((std::string(r.name) + (balance.heard ? std::string(": ") + wordFor(balance.coverage[k]) : "")).c_str());
    ImGui::PopFont();
    ImGui::TextUnformatted(r.what);
    if (balance.heard) {
        const Coverage c = balance.coverage[k];
        if (c == Coverage::Strong) ImGui::TextUnformatted((std::string("Too much? ") + r.tame).c_str());
        else if (c != Coverage::Fine) ImGui::TextUnformatted((std::string("To fill it: ") + r.fill).c_str());
        std::array<float, MixPicture::kParts> shares{};
        for (int i = 0; i < MixPicture::kParts; ++i) shares[static_cast<std::size_t>(i)] = picture.shareOfRange(i, r);
        const std::string from = sharesText(engine, presets, shares);
        if (!from.empty() && c != Coverage::Empty) {
            ImGui::PushStyleColor(ImGuiCol_Text, s.theme.muted);
            ImGui::TextUnformatted(("What sounds here:" + from).c_str());
            ImGui::PopStyleColor();
        }
    }
    ImGui::PopTextWrapPos();
}

}  // namespace

std::string visualizerNote(const PanelState& state) {
    if (!state.prefs.showVisualizer || !state.mixPicture.balance().heard) return "What your mix covers, and where the gaps are";
    int off = 0;
    for (const Coverage c : state.mixPicture.balance().coverage) off += c == Coverage::Fine ? 0 : 1;
    return off == 0 ? "Every range is covered" : std::to_string(kRanges - off) + " of " + std::to_string(kRanges) + " ranges are as in finished songs";
}

void drawVisualizer(const Style& s, PanelState& state, AudioEngine& engine, const PresetStore& presets) {
    const float all = ImGui::GetContentRegionAvail().x, gap = 1.f * s.px;
    const ImVec2 top = ImGui::GetCursorScreenPos();
    if (all > 66.f * s.px) {
        const float waves = std::floor(0.4f * all);
        // Side by side they are equally high, until there are so many tracks that their lanes would be too thin to read.
        const float lanes = 5.2f + 1.5f * static_cast<float>(engine.tracks().trackCount());
        waveforms(s, state, engine, presets, ImVec2(waves, std::max(kPlotH + kAxisH + kCellH, lanes) * s.px));
        ImGui::SetCursorScreenPos(ImVec2(top.x + waves + gap, top.y));
        ImGui::BeginGroup();
        frequencies(s, state, engine, presets, all - waves - gap);
        advice(s, state, engine, presets);
        ImGui::EndGroup();
    } else {
        frequencies(s, state, engine, presets, all);
        advice(s, state, engine, presets);
        ImGui::Spacing();
        waveforms(s, state, engine, presets, ImVec2(all, std::max(kWaveH, 4.f + 1.6f * static_cast<float>(engine.tracks().trackCount())) * s.px));
    }
    explain(s, "visual", top, ImVec2(top.x + all, std::max(ImGui::GetCursorScreenPos().y, top.y + 1.f)));
}

}  // namespace synth::ui
