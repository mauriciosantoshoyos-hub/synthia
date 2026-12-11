// SPDX-License-Identifier: GPL-3.0-or-later
#include "app.h"

#include "core/dsp.h"
#include "graphs.h"
#include "modules/oscillator.h"
#include "theme.h"
#include "widgets.h"

#include "imgui.h"
#include "implot.h"

#include <cmath>
#include <vector>

namespace synth {

static void oscPreview(Oscillator& osc, std::vector<float>& buf) {
    buf.resize(256);
    Oscillator tmp = osc;
    tmp.prepare(48000.f, 256);
    tmp.reset();
    AudioBlock block;
    block.channels[0] = buf.data();
    block.numChannels = 1;
    block.numFrames = 256;
    Context ctx;
    ctx.setSampleRate(48000.f);
    tmp.setNote(69.f);
    tmp.process(block, ctx);
}

void drawApp(AudioEngine& engine) {
    Voice& v = engine.voices().voice();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::Begin("Synth", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);

    ImGui::TextUnformatted("Synth");
    ImGui::SameLine(120);
    ImGui::TextDisabled("Preset");
    ImGui::SameLine();
    ImGui::BeginDisabled();
    if (ImGui::Button("<")) {
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(160);
    const char* preset = "Init";
    ImGui::Combo("##preset", nullptr, &preset, 1);
    ImGui::SameLine();
    ImGui::Button(">");
    ImGui::SameLine();
    ImGui::Button("Save");
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::Text("Rate  %.0f Hz   Buffer %d   Latency %.1f ms", static_cast<double>(engine.sampleRate()),
                engine.blockSize(), static_cast<double>(engine.latencyMs()));
    ImGui::SameLine();
    if (ImGui::Button("Panic")) engine.panic();

    ImGui::Separator();
    ImGui::Text("MIDI input  Device: Virtual   Routing: channel 1   Last note: —");
    ImGui::Separator();

    const auto& col = theme::colors();
    ui::moduleCard("Oscillator", col.osc, ImVec2(280, 220));
    int wave = static_cast<int>(std::lround(v.osc().param(Oscillator::PWave)));
    const char* waves[] = {"Sine", "Saw", "Square"};
    if (ui::modeButtons("wave", &wave, waves, 3)) v.osc().setParam(Oscillator::PWave, static_cast<float>(wave));
    static std::vector<float> waveBuf;
    oscPreview(v.osc(), waveBuf);
    ui::plotWave("##oscw", waveBuf.data(), static_cast<int>(waveBuf.size()), ImVec2(260, 80));
    ui::paramKnob(v.osc(), Oscillator::POctave);
    ImGui::SameLine();
    ui::paramKnob(v.osc(), Oscillator::PFine);
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::SameLine();
    ui::moduleCard("Envelope", col.env, ImVec2(320, 220));
    ui::plotAdsr(v.env().param(Envelope::PAttack), v.env().param(Envelope::PDecay),
                 v.env().param(Envelope::PSustain), v.env().param(Envelope::PRelease), ImVec2(300, 80));
    ui::paramKnob(v.env(), Envelope::PAttack);
    ImGui::SameLine();
    ui::paramKnob(v.env(), Envelope::PDecay);
    ImGui::SameLine();
    ui::paramKnob(v.env(), Envelope::PSustain);
    ImGui::SameLine();
    ui::paramKnob(v.env(), Envelope::PRelease);
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::SameLine();
    ui::moduleCard("Amp", col.amp, ImVec2(220, 220));
    ui::paramKnob(v.amp(), Amp::PGain);
    ImGui::SameLine();
    ui::paramKnob(v.amp(), Amp::PVelSens);
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::Separator();
    ui::moduleCard("Voice 1 output", col.amp, ImVec2(360, 180));
    static float scope[1024];
    int n = 0;
    float s = 0.f;
    while (n < 1024 && engine.scope().pop(s)) scope[n++] = s;
    static float hold[1024];
    static int holdN = 256;
    if (n > 0) {
        holdN = n;
        for (int i = 0; i < n; ++i) hold[i] = scope[i];
    }
    ui::plotScope(hold, holdN, ImVec2(340, 100));
    ui::levelMeter(linToDb(engine.outputPeak()), ImVec2(200, 16));
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::TextDisabled("Keys: Z X C V B N M  play C4–B4   Q = panic");
    ImGui::End();
}

}  // namespace synth
