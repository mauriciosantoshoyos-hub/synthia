// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/icons.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <utility>
#include <vector>

namespace synth::ui {
namespace {

constexpr float kPi = 3.14159265f;

/// Draws in a square from -1 to 1, with y pointing down.
struct Pen {
    ImDrawList* dl;
    ImVec2 center;
    float r;
    ImU32 color;
    float line;

    ImVec2 at(float x, float y) const { return ImVec2(center.x + x * r, center.y + y * r); }
    void path(std::initializer_list<ImVec2> points, bool closed = false) const {
        for (const ImVec2& p : points) dl->PathLineTo(at(p.x, p.y));
        dl->PathStroke(color, closed ? ImDrawFlags_Closed : ImDrawFlags_None, line);
    }
    void shape(std::initializer_list<ImVec2> points) const {
        for (const ImVec2& p : points) dl->PathLineTo(at(p.x, p.y));
        dl->PathFillConcave(color);
    }
    /// @param from,to In turns, clockwise from the right.
    void arc(float x, float y, float radius, float from = 0.f, float to = 1.f) const {
        dl->PathArcTo(at(x, y), radius * r, from * 2 * kPi, to * 2 * kPi, 24);
        dl->PathStroke(color, ImDrawFlags_None, line);
    }
    void dot(float x, float y, float radius) const { dl->AddCircleFilled(at(x, y), radius * r, color, 16); }
    void box(float x0, float y0, float x1, float y1, float round = 0.f) const { dl->AddRect(at(x0, y0), at(x1, y1), color, round * r, 0, line); }
    void block(float x0, float y0, float x1, float y1, float round = 0.f) const { dl->AddRectFilled(at(x0, y0), at(x1, y1), color, round * r); }
};

void speaker(const Pen& p) { p.shape({{-0.95f, -0.32f}, {-0.6f, -0.32f}, {-0.1f, -0.8f}, {-0.1f, 0.8f}, {-0.6f, 0.32f}, {-0.95f, 0.32f}}); }

/// A tray with an arrow above it.
void tray(const Pen& p, bool out) {
    p.path({{-0.85f, 0.25f}, {-0.85f, 0.85f}, {0.85f, 0.85f}, {0.85f, 0.25f}});
    p.path({{0.f, -0.85f}, {0.f, 0.4f}});
    if (out) p.path({{-0.45f, -0.4f}, {0.f, -0.87f}, {0.45f, -0.4f}});
    else p.path({{-0.45f, -0.03f}, {0.f, 0.42f}, {0.45f, -0.03f}});
}

/// An arrow that turns back. `side` is -1 for Undo and 1 for Redo.
void turnBack(const Pen& p, float side) {
    p.path({{side * 0.35f, -0.85f}, {side * 0.85f, -0.35f}, {side * 0.35f, 0.15f}});
    p.path({{side * 0.8f, -0.35f}, {side * -0.3f, -0.35f}});
    if (side < 0) p.arc(0.3f, 0.2f, 0.55f, -0.25f, 0.25f);
    else p.arc(-0.3f, 0.2f, 0.55f, 0.25f, 0.75f);
    p.path({{side * -0.3f, 0.75f}, {side * 0.3f, 0.75f}});
}

void gear(const Pen& p) {
    constexpr int kTeeth = 8;
    for (int i = 0; i < kTeeth; ++i) {
        const float a = 2 * kPi * static_cast<float>(i) / kTeeth;
        p.dl->AddLine(p.at(0.62f * std::cos(a), 0.62f * std::sin(a)), p.at(0.95f * std::cos(a), 0.95f * std::sin(a)), p.color, 1.9f * p.line);
    }
    p.arc(0.f, 0.f, 0.6f);
    p.arc(0.f, 0.f, 0.22f);
}

void sun(const Pen& p) {
    p.dot(0.f, 0.f, 0.42f);
    for (int i = 0; i < 8; ++i) {
        const float a = 2 * kPi * static_cast<float>(i) / 8;
        p.dl->AddLine(p.at(0.65f * std::cos(a), 0.65f * std::sin(a)), p.at(0.95f * std::cos(a), 0.95f * std::sin(a)), p.color, p.line);
    }
}

void moon(const Pen& p) {
    // The outer edge is most of a circle, and the inner one a part of another.
    std::vector<ImVec2> edge;
    for (int i = 0; i <= 20; ++i) {
        const float a = kPi * (0.32f + 1.36f * static_cast<float>(i) / 20.f);
        edge.push_back(p.at(0.15f + 0.85f * std::cos(a), 0.85f * std::sin(a)));
    }
    const ImVec2 last = edge.back(), first = edge.front();
    const ImVec2 bulge = p.at(-0.55f, 0.f);
    for (int i = 1; i < 12; ++i) {
        const float t = static_cast<float>(i) / 12.f, u = 1.f - t;
        edge.push_back(ImVec2(u * u * last.x + 2 * u * t * bulge.x + t * t * first.x, u * u * last.y + 2 * u * t * bulge.y + t * t * first.y));
    }
    p.dl->AddConcavePolyFilled(edge.data(), static_cast<int>(edge.size()), p.color);
}

void scissors(const Pen& p) {
    p.arc(-0.5f, 0.6f, 0.28f);
    p.arc(0.5f, 0.6f, 0.28f);
    p.path({{-0.34f, 0.37f}, {0.5f, -0.9f}});
    p.path({{0.34f, 0.37f}, {-0.5f, -0.9f}});
}

void loopArrows(const Pen& p) {
    p.path({{-0.85f, 0.05f}, {-0.85f, -0.45f}, {0.75f, -0.45f}});
    p.path({{0.4f, -0.85f}, {0.8f, -0.45f}, {0.4f, -0.05f}});
    p.path({{0.85f, -0.05f}, {0.85f, 0.45f}, {-0.75f, 0.45f}});
    p.path({{-0.4f, 0.85f}, {-0.8f, 0.45f}, {-0.4f, 0.05f}});
}

void magnet(const Pen& p) {
    const Pen thick{p.dl, p.center, p.r, p.color, 2.4f * p.line};
    thick.arc(0.f, 0.15f, 0.58f, 0.f, 0.5f);
    thick.path({{-0.58f, 0.17f}, {-0.58f, -0.35f}});
    thick.path({{0.58f, 0.17f}, {0.58f, -0.35f}});
    p.block(-0.58f - 1.2f * p.line / p.r, -0.85f, -0.58f + 1.2f * p.line / p.r, -0.52f);
    p.block(0.58f - 1.2f * p.line / p.r, -0.85f, 0.58f + 1.2f * p.line / p.r, -0.52f);
}

void magnifier(const Pen& p, bool plus) {
    p.arc(-0.2f, -0.2f, 0.62f);
    p.dl->AddLine(p.at(0.28f, 0.28f), p.at(0.9f, 0.9f), p.color, 1.7f * p.line);
    p.path({{-0.5f, -0.2f}, {0.1f, -0.2f}});
    if (plus) p.path({{-0.2f, -0.5f}, {-0.2f, 0.1f}});
}

/// Everything moves towards a line on one side.
void nudge(const Pen& p, float side) {
    p.path({{side * 0.9f, -0.75f}, {side * 0.9f, 0.75f}});
    p.path({{side * -0.85f, 0.f}, {side * 0.5f, 0.f}});
    p.path({{side * 0.1f, -0.45f}, {side * 0.55f, 0.f}, {side * 0.1f, 0.45f}});
}

}  // namespace

Icon iconFor(std::string_view label) {
    static constexpr std::array<std::pair<std::string_view, Icon>, 69> kSigns{{
        {"New Project", Icon::NewPage}, {"Close", Icon::Close}, {"Save first", Icon::Save}, {"Save Project", Icon::Save}, {"Save Preset", Icon::Save}, {"Save", Icon::Save}, {"Save as a new recording", Icon::Save},
        {"Import Project", Icon::Folder}, {"Files and quality…", Icon::Folder}, {"Open it", Icon::Folder}, {"Open the folder", Icon::Folder},
        {"Setups…", Icon::Sliders}, {"Click", Icon::Metronome}, {"Settings", Icon::Gear}, {"Map controls", Icon::Pads}, {"Help", Icon::Question},
        {"Panic", Icon::Warning}, {"More…", Icon::Dots}, {"Export Track", Icon::Export}, {"Import Track…", Icon::Import}, {"Import", Icon::Import},
        {"+ Add a track", Icon::Piano}, {"+ Add a mic track", Icon::Microphone}, {"Loop", Icon::Loop}, {"Repeat", Icon::Loop},
        {"Hear me", Icon::Headphones}, {"Edit", Icon::Pencil}, {"Rename", Icon::Pencil}, {"Clear", Icon::Trash}, {"Clear…", Icon::Trash},
        {"Undo", Icon::Undo}, {"Undo clear", Icon::Undo}, {"Redo", Icon::Redo}, {"Pattern…", Icon::Steps}, {"Fit", Icon::Fit}, {"Show all", Icon::Fit},
        {"Look for devices again", Icon::Refresh}, {"Read files again", Icon::Refresh}, {"Done", Icon::Check}, {"Dark", Icon::Moon}, {"Light", Icon::Sun},
        {"Keep", Icon::Keep}, {"Cut", Icon::Scissors}, {"Silence", Icon::Silence}, {"Copy", Icon::Copy}, {"Paste", Icon::Paste},
        {"Quieter", Icon::Quieter}, {"Louder", Icon::Louder}, {"Loudest", Icon::Loudest}, {"Fade in", Icon::FadeIn}, {"Fade out", Icon::FadeOut},
        {"Reverse", Icon::Reverse}, {"Earlier", Icon::Earlier}, {"Later", Icon::Later}, {"Snap", Icon::Magnet}, {"Zoom in", Icon::ZoomIn},
        {"Zoom out", Icon::ZoomOut}, {"Measure", Icon::Metronome}, {"Overview", Icon::Question},
        {"To the beginning", Icon::ToStart}, {"Back a bar", Icon::Back}, {"Play the song", Icon::Play}, {"Pause the song", Icon::Pause}, {"Stop the song", Icon::Stop},
        {"Forward a bar", Icon::Forward}, {"To the end", Icon::ToEnd}, {"Faders", Icon::Faders}, {"Fold the others", Icon::Rows}, {"Edit the sound…", Icon::Pencil},
    }};
    const std::string_view shown = label.substr(0, label.find("##"));
    const auto found = std::find_if(kSigns.begin(), kSigns.end(), [&](const auto& sign) { return sign.first == shown; });
    return found == kSigns.end() ? Icon::None : found->second;
}

void drawIcon(ImDrawList* dl, Icon icon, ImVec2 center, float size, ImU32 color) {
    const Pen p{dl, center, 0.5f * size, color, std::max(1.2f, 0.105f * size)};
    switch (icon) {
    case Icon::Save:
        p.path({{-0.85f, -0.85f}, {0.5f, -0.85f}, {0.85f, -0.5f}, {0.85f, 0.85f}, {-0.85f, 0.85f}}, true);
        p.block(-0.45f, -0.85f, 0.3f, -0.35f);
        p.box(-0.45f, 0.15f, 0.45f, 0.85f);
        break;
    case Icon::NewPage:
        p.path({{0.25f, -0.9f}, {-0.7f, -0.9f}, {-0.7f, 0.9f}, {0.7f, 0.9f}, {0.7f, -0.45f}}, true);
        p.path({{-0.35f, 0.2f}, {0.35f, 0.2f}});
        p.path({{0.f, -0.15f}, {0.f, 0.55f}});
        break;
    case Icon::Close:
        p.path({{-0.65f, -0.65f}, {0.65f, 0.65f}});
        p.path({{0.65f, -0.65f}, {-0.65f, 0.65f}});
        break;
    case Icon::Folder:
        p.path({{-0.9f, 0.7f}, {-0.9f, -0.65f}, {-0.3f, -0.65f}, {-0.05f, -0.38f}, {0.9f, -0.38f}, {0.9f, 0.7f}}, true);
        p.path({{-0.9f, -0.05f}, {0.9f, -0.05f}});
        break;
    case Icon::Sliders:
        for (const auto& [y, x] : {std::pair{-0.6f, 0.3f}, std::pair{0.f, -0.4f}, std::pair{0.6f, 0.1f}}) {
            p.path({{-0.9f, y}, {0.9f, y}});
            p.dot(x, y, 0.24f);
        }
        break;
    case Icon::Metronome:
        p.path({{-0.35f, -0.85f}, {0.35f, -0.85f}, {0.75f, 0.85f}, {-0.75f, 0.85f}}, true);
        p.path({{-0.62f, 0.35f}, {0.62f, 0.35f}});
        p.path({{0.f, 0.35f}, {0.75f, -0.7f}});
        break;
    case Icon::Gear: gear(p); break;
    case Icon::Pads:
        for (const float y : {-0.65f, 0.f, 0.65f})
            for (const float x : {-0.65f, 0.f, 0.65f}) p.block(x - 0.23f, y - 0.23f, x + 0.23f, y + 0.23f, 0.08f);
        break;
    case Icon::Question:
        p.arc(0.f, 0.f, 0.92f);
        p.arc(0.f, -0.2f, 0.32f, 0.5f, 1.12f);
        p.path({{0.23f, 0.02f}, {0.f, 0.2f}, {0.f, 0.3f}});
        p.dot(0.f, 0.56f, 0.12f);
        break;
    case Icon::Warning:
        p.path({{0.f, -0.8f}, {0.92f, 0.8f}, {-0.92f, 0.8f}}, true);
        p.path({{0.f, -0.25f}, {0.f, 0.25f}});
        p.dot(0.f, 0.52f, 0.11f);
        break;
    case Icon::Dots:
        for (const float x : {-0.65f, 0.f, 0.65f}) p.dot(x, 0.f, 0.19f);
        break;
    case Icon::Export: tray(p, true); break;
    case Icon::Import: tray(p, false); break;
    case Icon::Piano:
        p.box(-0.9f, -0.7f, 0.9f, 0.7f);
        for (const float x : {-0.3f, 0.3f}) {
            p.path({{x, 0.1f}, {x, 0.7f}});
            p.block(x - 0.17f, -0.7f, x + 0.17f, 0.12f);
        }
        break;
    case Icon::Microphone:
        p.block(-0.32f, -0.95f, 0.32f, 0.25f, 0.32f);
        p.arc(0.f, -0.05f, 0.62f, 0.f, 0.5f);
        p.path({{0.f, 0.57f}, {0.f, 0.9f}});
        p.path({{-0.4f, 0.9f}, {0.4f, 0.9f}});
        break;
    case Icon::Loop: loopArrows(p); break;
    case Icon::Headphones:
        p.arc(0.f, 0.05f, 0.78f, 0.5f, 1.f);
        p.block(-0.95f, 0.05f, -0.5f, 0.8f, 0.15f);
        p.block(0.5f, 0.05f, 0.95f, 0.8f, 0.15f);
        break;
    case Icon::Pencil:
        p.path({{-0.85f, 0.85f}, {-0.72f, 0.35f}, {0.45f, -0.82f}, {0.82f, -0.45f}, {-0.35f, 0.72f}}, true);
        p.path({{0.15f, -0.52f}, {0.52f, -0.15f}});
        break;
    case Icon::Trash:
        p.path({{-0.85f, -0.6f}, {0.85f, -0.6f}});
        p.path({{-0.3f, -0.6f}, {-0.3f, -0.9f}, {0.3f, -0.9f}, {0.3f, -0.6f}});
        p.path({{-0.65f, -0.6f}, {-0.55f, 0.88f}, {0.55f, 0.88f}, {0.65f, -0.6f}});
        p.path({{-0.2f, -0.25f}, {-0.2f, 0.5f}});
        p.path({{0.2f, -0.25f}, {0.2f, 0.5f}});
        break;
    case Icon::Undo: turnBack(p, -1.f); break;
    case Icon::Redo: turnBack(p, 1.f); break;
    case Icon::Steps:
        for (const auto& [x, y] : {std::pair{-0.68f, 0.5f}, std::pair{-0.23f, 0.f}, std::pair{0.23f, -0.5f}, std::pair{0.68f, 0.f}}) p.block(x - 0.2f, y - 0.2f, x + 0.2f, y + 0.2f);
        break;
    case Icon::Fit:
        p.path({{-0.9f, -0.7f}, {-0.9f, 0.7f}});
        p.path({{0.9f, -0.7f}, {0.9f, 0.7f}});
        p.path({{-0.55f, 0.f}, {0.55f, 0.f}});
        p.path({{-0.25f, -0.35f}, {-0.6f, 0.f}, {-0.25f, 0.35f}});
        p.path({{0.25f, -0.35f}, {0.6f, 0.f}, {0.25f, 0.35f}});
        break;
    case Icon::Refresh:
        p.arc(0.f, 0.f, 0.75f, 0.05f, 0.85f);
        p.shape({{0.12f, -0.62f}, {0.85f, -0.95f}, {0.85f, -0.15f}});
        break;
    case Icon::Check: p.path({{-0.8f, 0.05f}, {-0.25f, 0.6f}, {0.85f, -0.6f}}); break;
    case Icon::Moon: moon(p); break;
    case Icon::Sun: sun(p); break;
    case Icon::Keep:
        p.path({{-0.55f, -0.85f}, {-0.9f, -0.85f}, {-0.9f, 0.85f}, {-0.55f, 0.85f}});
        p.path({{0.55f, -0.85f}, {0.9f, -0.85f}, {0.9f, 0.85f}, {0.55f, 0.85f}});
        for (const auto& [x, h] : {std::pair{-0.4f, 0.3f}, std::pair{0.f, 0.6f}, std::pair{0.4f, 0.4f}}) p.path({{x, -h}, {x, h}});
        break;
    case Icon::Scissors: scissors(p); break;
    case Icon::Silence:
        speaker(p);
        p.path({{0.3f, -0.35f}, {0.95f, 0.35f}});
        p.path({{0.95f, -0.35f}, {0.3f, 0.35f}});
        break;
    case Icon::Copy:
        p.path({{0.35f, -0.5f}, {0.35f, -0.9f}, {-0.85f, -0.9f}, {-0.85f, 0.4f}, {-0.4f, 0.4f}});
        p.box(-0.35f, -0.45f, 0.85f, 0.9f);
        break;
    case Icon::Paste:
        p.path({{-0.4f, -0.7f}, {-0.8f, -0.7f}, {-0.8f, 0.9f}, {0.8f, 0.9f}, {0.8f, -0.7f}, {0.4f, -0.7f}});
        p.block(-0.4f, -0.92f, 0.4f, -0.48f, 0.1f);
        p.path({{-0.4f, 0.f}, {0.4f, 0.f}});
        p.path({{-0.4f, 0.45f}, {0.4f, 0.45f}});
        break;
    case Icon::Quieter:
        speaker(p);
        p.path({{0.25f, 0.f}, {0.95f, 0.f}});
        break;
    case Icon::Louder:
        speaker(p);
        p.path({{0.25f, 0.f}, {0.95f, 0.f}});
        p.path({{0.6f, -0.35f}, {0.6f, 0.35f}});
        break;
    case Icon::Loudest:
        p.path({{-0.9f, -0.88f}, {0.9f, -0.88f}});
        for (const auto& [x, top] : {std::pair{-0.6f, 0.1f}, std::pair{0.f, -0.55f}, std::pair{0.6f, -0.2f}}) p.block(x - 0.2f, top, x + 0.2f, 0.9f);
        break;
    case Icon::FadeIn: p.shape({{-0.95f, 0.75f}, {0.95f, -0.75f}, {0.95f, 0.75f}}); break;
    case Icon::FadeOut: p.shape({{0.95f, 0.75f}, {-0.95f, 0.75f}, {-0.95f, -0.75f}}); break;
    case Icon::Reverse:
        p.shape({{0.f, -0.7f}, {0.f, 0.7f}, {-0.95f, 0.f}});
        p.shape({{0.9f, -0.7f}, {0.9f, 0.7f}, {-0.05f, 0.f}});
        break;
    case Icon::Earlier: nudge(p, -1.f); break;
    case Icon::Later: nudge(p, 1.f); break;
    case Icon::Magnet: magnet(p); break;
    case Icon::ZoomIn: magnifier(p, true); break;
    case Icon::ZoomOut: magnifier(p, false); break;
    case Icon::ToStart:
        p.block(-0.85f, -0.7f, -0.58f, 0.7f);
        p.shape({{0.8f, -0.7f}, {0.8f, 0.7f}, {-0.45f, 0.f}});
        break;
    case Icon::Back:
        p.shape({{0.f, -0.65f}, {0.f, 0.65f}, {-0.9f, 0.f}});
        p.shape({{0.9f, -0.65f}, {0.9f, 0.65f}, {0.f, 0.f}});
        break;
    case Icon::Play: p.shape({{-0.6f, -0.85f}, {0.85f, 0.f}, {-0.6f, 0.85f}}); break;
    case Icon::Pause:
        p.block(-0.6f, -0.75f, -0.15f, 0.75f);
        p.block(0.15f, -0.75f, 0.6f, 0.75f);
        break;
    case Icon::Stop: p.block(-0.68f, -0.68f, 0.68f, 0.68f); break;
    case Icon::Forward:
        p.shape({{0.f, 0.65f}, {0.f, -0.65f}, {0.9f, 0.f}});
        p.shape({{-0.9f, 0.65f}, {-0.9f, -0.65f}, {0.f, 0.f}});
        break;
    case Icon::ToEnd:
        p.block(0.58f, -0.7f, 0.85f, 0.7f);
        p.shape({{-0.8f, 0.7f}, {-0.8f, -0.7f}, {0.45f, 0.f}});
        break;
    case Icon::Faders:
        for (const auto& [x, y] : {std::pair{-0.65f, 0.25f}, std::pair{0.f, -0.4f}, std::pair{0.65f, 0.05f}}) {
            p.path({{x, -0.9f}, {x, 0.9f}});
            p.block(x - 0.27f, y - 0.17f, x + 0.27f, y + 0.17f);
        }
        break;
    case Icon::Rows:
        p.box(-0.85f, -0.85f, 0.85f, 0.f);
        p.path({{-0.85f, 0.4f}, {0.85f, 0.4f}});
        p.path({{-0.85f, 0.8f}, {0.85f, 0.8f}});
        break;
    case Icon::None:
    case Icon::Count: break;
    }
}

}  // namespace synth::ui
