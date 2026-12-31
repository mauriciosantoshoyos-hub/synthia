// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/mic_panel.h"

#include "gui/preset_menus.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace synth::ui {
namespace {

/// Offer "none chosen" first, and keep showing a chosen device while it is unplugged.
void devicePicker(PanelState& state, float width) {
    std::string& chosen = state.prefs.micDevice;
    std::vector<std::string> items{"System default"};
    items.insert(items.end(), state.mic.devices.begin(), state.mic.devices.end());
    auto at = std::find(items.begin() + 1, items.end(), chosen);
    if (!chosen.empty() && at == items.end()) at = items.insert(items.end(), chosen + " (not connected)");
    const int picked = pick("##mic", items, chosen.empty() ? 0 : static_cast<int>(at - items.begin()), width);
    if (picked == 0) chosen.clear();
    else if (picked > 0 && picked <= static_cast<int>(state.mic.devices.size())) chosen = state.mic.devices[static_cast<std::size_t>(picked - 1)];
}

float meterShare(float level) { return clampf((linToDb(level) + 60.f) / 60.f, 0.f, 1.f); }

/// The bar of the meter alone. Loud sound turns it red, because it may be distorted before it even gets here.
void meterBar(const Style& s, ImVec2 a, ImVec2 b, float level) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float round = std::min(0.3f * s.px, 0.5f * (b.y - a.y));
    dl->AddRectFilled(a, b, packColor(s.theme.graph), round);
    const float share = meterShare(level);
    if (share > 0.f) dl->AddRectFilled(a, ImVec2(a.x + (b.x - a.x) * share, b.y), packColor(level > 0.98f ? s.theme.record : level > 0.7f ? s.theme.accent : s.theme.modulation), round);
}

}  // namespace

void followMic(PanelState& state, AudioEngine& engine) {
    state.micLevel = std::max(engine.takeMicPeak(), state.micLevel * std::exp(-6.f * ImGui::GetIO().DeltaTime));
    for (int v = 0; v < kMaxTracks; ++v) engine.tracks().track(v).mic().takes().tidy();
    engine.setMicDelay(static_cast<float>(state.prefs.micDelayMs));
    if (const auto late = engine.latencyMeter().takeResult()) {
        state.prefs.micDelayMs = static_cast<int>(std::lround(1000.f * static_cast<float>(*late) / engine.sampleRate()));
        say(state, "Measured: " + std::to_string(state.prefs.micDelayMs) + " ms. Recordings are moved by that much, so they are in time.", 10.0);
    }
    if (engine.latencyMeter().takeFailure())
        say(state, "The microphone didn't hear the clicks. Turn the speakers up, or hold the microphone to the headphones, and try again.", 12.0);
}

void micSettings(const Style& s, PanelState& state, AudioEngine& engine, float column, float field) {
    UiPrefs& p = state.prefs;
    const auto label = [&](const char* text) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(text);
        ImGui::SameLine(column);
    };
    label("Device");
    devicePicker(state, field);
    if (state.mic.channels > 1) {
        label("Input");
        for (int i = 0; i < state.mic.channels; ++i) {
            if (i) ImGui::SameLine();
            if (button(s, std::to_string(i + 1).c_str(), std::min(p.micChannel, state.mic.channels - 1) == i)) p.micChannel = i;
            hint("The socket that the microphone is plugged into.");
        }
    }
    if (state.mic.wanted) {
        label("Level");
        const ImVec2 a = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(field, em::kRow * s.px));
        meterBar(s, ImVec2(a.x, a.y + 0.45f * s.px), ImVec2(a.x + field, a.y + 1.25f * s.px), state.micLevel);
        ImGui::SetCursorPosX(column);
        if (!state.mic.running) ImGui::TextColored(s.theme.accent, "No microphone: %s", state.mic.status.c_str());
        else {
            ImGui::PushTextWrapPos(column + 24.f * s.px < ImGui::GetWindowWidth() ? 0.f : ImGui::GetWindowWidth());
            ImGui::TextDisabled("Sing as loud as you will. It should stay out of the red.");
            ImGui::PopTextWrapPos();
        }
    }
    label("Delay");
    const bool automatic = p.micDelayMs < 0;
    if (button(s, "Automatic", automatic)) p.micDelayMs = -1;
    hint("A guess from the size of the audio buffer. Measuring is better.");
    static const ParamInfo delay{"delay", "Delay", 0, 700, 0, "ms", ParamCurve::Linear, false, 1};
    const float shown = automatic ? 1000.f * static_cast<float>(engine.micDelay()) / engine.sampleRate() : static_cast<float>(p.micDelayMs);
    ImGui::SameLine();
    slider(s, {delay, shown, [&](float v) { p.micDelayMs = static_cast<int>(std::lround(v)); }}, 7.f * s.px, std::to_string(std::lround(shown)) + " ms");
    hint("How much later your voice arrives than you heard the music. Recordings are moved back by that. If they sound late, raise it.");
    explain(s, "mic.delay");
    ImGui::SameLine();
    const bool measuring = engine.latencyMeter().running();
    ImGui::BeginDisabled(measuring || !state.mic.running);
    if (button(s, measuring ? "Listening…###measure" : "Measure###measure")) {
        engine.clock().setPlaying(false);
        engine.latencyMeter().start();
    }
    ImGui::EndDisabled();
    hint("Plays five clicks and listens for them with the microphone. Use speakers, or hold the microphone to your headphones.");
    explain(s, "mic.delay");
}

void micMeter(const Style& s, PanelState& state, AudioEngine& engine, ImVec2 size) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (button(s, "##mic", false, size)) ImGui::OpenPopup("Microphone");
    const bool works = state.mic.running;
    hint(works ? "How loud your microphone is: " + state.mic.status + "\nClick to choose another one, or to measure its delay." : "No microphone: " + state.mic.status + "\nClick to choose one.");
    explain(s, "mic.level");
    const float pad = 0.45f * s.px;
    const char* const name = works ? "Mic" : "No mic";
    const float w = s.small->CalcTextSizeA(s.small->FontSize, FLT_MAX, 0.f, name).x;
    textAt(s.small, ImVec2(p.x + pad, p.y + (size.y - s.small->FontSize) * 0.5f), size.x - 2 * pad, 0.f, packColor(works ? s.theme.text : s.theme.accent), name);
    if (works) meterBar(s, ImVec2(p.x + 2 * pad + w, p.y + size.y * 0.36f), ImVec2(p.x + size.x - pad, p.y + size.y * 0.64f), state.micLevel);
    if (!ImGui::BeginPopup("Microphone")) return;
    ImGui::PushFont(s.bold);
    ImGui::TextUnformatted("Microphone");
    ImGui::PopFont();
    ImGui::TextDisabled("For all mic tracks.");
    micSettings(s, state, engine, 7.f * s.px, 17.f * s.px);
    ImGui::Spacing();
    if (button(s, "Look for devices again")) state.refreshDevices = true;
    ImGui::EndPopup();
}

void hearButton(const Style& s, MicPart& mic, const std::string& target, ImVec2 size) {
    if (litButton(s, "Hear me", mic.hears(), s.theme.modulation, s.theme.onModulation, size)) mic.setHears(!mic.hears());
    hint(mic.hears() ? "You hear yourself through this track, with its effects. Click to stop." : "Hear yourself through this track, with its effects.\nUse headphones: with speakers it can howl.");
    mappable(s, target);
}

std::string takeTime(const Take& take) {
    const int seconds = static_cast<int>(std::lround(static_cast<float>(take.frames()) / take.rate()));
    char text[16];
    std::snprintf(text, sizeof text, "%d:%02d", seconds / 60, seconds % 60);
    return text;
}

void waveform(const Take& take, ImVec2 a, ImVec2 b, double from, double to, ImU32 ink) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float middle = 0.5f * (a.y + b.y), half = 0.5f * (b.y - a.y);
    const int columns = static_cast<int>(b.x - a.x);
    const ImVec2 clipA = dl->GetClipRectMin(), clipB = dl->GetClipRectMax();
    for (int x = std::max(0, static_cast<int>(clipA.x - a.x)); x < std::min(columns, static_cast<int>(clipB.x - a.x) + 1); ++x) {
        const double p = from + (to - from) * x / columns, q = from + (to - from) * (x + 1) / columns;
        if (p >= 1.0) break;
        // Quiet passages would be a flat line without the root.
        const float h = std::max(0.5f, half * std::sqrt(std::min(1.f, take.peak(p, std::min(1.0, q)))));
        dl->AddRectFilled(ImVec2(a.x + static_cast<float>(x), middle - h), ImVec2(a.x + static_cast<float>(x) + 1.f, middle + h), ink);
    }
}

void takePicture(const Style& s, AudioEngine& engine, Track& track, ImVec4 color, ImVec2 size) {
    const Theme& t = s.theme;
    Looper& loop = track.looper();
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + size.x, p.y + size.y);
    ImGui::Dummy(size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, q, packColor(t.graph), 0.25f * s.px);
    const int beats = static_cast<int>(loop.beats());
    for (int b = 4; b < beats; b += beats > 64 ? 16 : 4) {
        const float x = p.x + size.x * static_cast<float>(b) / static_cast<float>(beats);
        dl->AddLine(ImVec2(x, p.y), ImVec2(x, q.y), packColor(t.graphGrid), std::max(1.f, 0.05f * s.px));
    }
    const TakePtr take = track.mic().takes().get(loop.slot());
    const bool recording = loop.recording();
    std::string text;
    if (take) {
        // The loop's length in the take, because one of them may have been changed since.
        const double whole = loop.beats() * 60.0 / static_cast<double>(engine.clock().bpm()) * static_cast<double>(take->rate()) / take->frames();
        waveform(*take, ImVec2(p.x, p.y + 0.1f * s.px), ImVec2(q.x, q.y - 0.1f * s.px), 0.0, whole, packColor(recording ? t.record : loop.on() || engine.song().on() ? color : t.muted, 0.85f));
        if (std::fabs(take->bpm() - engine.clock().bpm()) >= 0.5f) text = "Sung at " + std::to_string(std::lround(take->bpm())) + " BPM";
    }
    if (engine.countIn() > 0 && recording) text = "Get ready… " + std::to_string(engine.countIn());
    else if (!take) text = "No take yet";
    if (!text.empty()) {
        const float w = std::min(size.x, s.small->CalcTextSizeA(s.small->FontSize, FLT_MAX, 0.f, text.c_str()).x + 0.8f * s.px);
        if (take) dl->AddRectFilled(p, ImVec2(p.x + w, q.y), packColor(t.graph, 0.8f), 0.25f * s.px);
        textAt(s.small, ImVec2(p.x + 0.4f * s.px, p.y + (size.y - s.small->FontSize) * 0.5f), size.x - 0.6f * s.px, 0.f, packColor(take || recording ? t.accent : t.muted), text);
    }
    if (loop.position() >= 0.f) {
        const float x = p.x + size.x * loop.position();
        dl->AddLine(ImVec2(x, p.y), ImVec2(x, q.y), packColor(recording ? t.record : t.accent), std::max(1.5f, 0.12f * s.px));
    }
    if (recording) dl->AddRect(p, q, packColor(t.record), 0.25f * s.px, 0, std::max(1.5f, 0.1f * s.px));
}

}  // namespace synth::ui
