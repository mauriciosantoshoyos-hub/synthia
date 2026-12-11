// SPDX-License-Identifier: GPL-3.0-or-later
#include "app.h"

#include "core/dsp.h"
#include "graphs.h"
#include "modules/oscillator.h"
#include "presets/preset_store.h"
#include "theme.h"
#include "widgets.h"

#include "imgui.h"
#include "implot.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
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
    Voice& v = engine.voices().selected();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::Begin("Synth", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);

    ImGui::TextUnformatted("Synth");
    ImGui::SameLine(80);
    ImGui::Text("Voices");
    ImGui::SameLine();
    int vc = engine.voices().voiceCount();
    ImGui::SetNextItemWidth(48);
    if (ImGui::SliderInt("##vc", &vc, 1, 8)) engine.voices().setVoiceCount(vc);
    ImGui::SameLine();
    for (int i = 0; i < engine.voices().voiceCount(); ++i) {
        char lab[32];
        std::snprintf(lab, sizeof(lab), "V%d", i + 1);
        if (i) ImGui::SameLine();
        const bool sel = engine.voices().selectedIndex() == i;
        if (sel) ImGui::PushStyleColor(ImGuiCol_Button, theme::colors().accent);
        if (ImGui::Button(lab)) engine.voices().setSelected(i);
        if (sel) ImGui::PopStyleColor();
    }
    ImGui::SameLine();
    static PresetStore store;
    static bool storeReady = false;
    if (!storeReady) {
        if (const char* d = std::getenv("SYNTH_PRESET_DIR")) store.addSearchPath(d);
        store.addSearchPath("presets");
        if (const char* home = std::getenv("HOME"))
            store.addSearchPath(std::filesystem::path(home) / ".local/share/synth/presets");
        store.scan();
        storeReady = true;
    }
    if (ImGui::Button("<")) store.prev(engine);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(160);
    int pi = store.index();
    std::vector<const char*> items;
    items.reserve(store.names().size());
    for (const auto& n : store.names()) items.push_back(n.c_str());
    if (!items.empty() && ImGui::Combo("##preset", &pi, items.data(), static_cast<int>(items.size()))) {
        store.load(engine, store.names()[static_cast<size_t>(pi)]);
    }
    ImGui::SameLine();
    if (ImGui::Button(">")) store.next(engine);
    ImGui::SameLine();
    if (ImGui::Button("Save")) {
        std::filesystem::path dir = "presets";
        if (const char* home = std::getenv("HOME"))
            dir = std::filesystem::path(home) / ".local/share/synth/presets";
        store.save(engine, store.current(), dir);
    }
    ImGui::SameLine();
    if (ImGui::Button("Init")) store.init(engine);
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
    ui::moduleCard("Noise", col.osc, ImVec2(180, 220));
    bool nOn = v.noise().param(Noise::POn) >= 0.5f;
    if (ui::toggle("On", &nOn)) v.noise().setParam(Noise::POn, nOn ? 1.f : 0.f);
    int ncol = static_cast<int>(std::lround(v.noise().param(Noise::PColor)));
    const char* cols[] = {"White", "Pink", "Brown"};
    if (ui::modeButtons("ncol", &ncol, cols, 3)) v.noise().setParam(Noise::PColor, static_cast<float>(ncol));
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::SameLine();
    ui::moduleCard("Mixer", col.amp, ImVec2(180, 220));
    ui::paramKnob(v.mix(), Mixer::POsc);
    ImGui::SameLine();
    ui::paramKnob(v.mix(), Mixer::PNoise);
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ui::moduleCard("Filters", col.filter, ImVec2(520, 200));
    bool lp = v.filters().param(FilterBank::PLpOn) >= 0.5f;
    if (ui::toggle("LP", &lp)) v.filters().setParam(FilterBank::PLpOn, lp ? 1.f : 0.f);
    ImGui::SameLine();
    ui::paramKnob(v.filters(), FilterBank::PLpCut);
    ImGui::SameLine();
    ui::paramKnob(v.filters(), FilterBank::PLpRes);
    bool hp = v.filters().param(FilterBank::PHpOn) >= 0.5f;
    if (ui::toggle("HP", &hp)) v.filters().setParam(FilterBank::PHpOn, hp ? 1.f : 0.f);
    ImGui::SameLine();
    ui::paramKnob(v.filters(), FilterBank::PHpCut);
    bool bp = v.filters().param(FilterBank::PBpOn) >= 0.5f;
    if (ui::toggle("BP", &bp)) v.filters().setParam(FilterBank::PBpOn, bp ? 1.f : 0.f);
    ImGui::SameLine();
    ui::paramKnob(v.filters(), FilterBank::PBpCut);
    ui::paramKnob(v.filters(), FilterBank::PVelOct);
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ui::moduleCard("LFO 1 pitch", col.env, ImVec2(260, 180));
    bool l1 = v.lfo1().param(Lfo::POn) >= 0.5f;
    if (ui::toggle("On##l1", &l1)) v.lfo1().setParam(Lfo::POn, l1 ? 1.f : 0.f);
    ui::paramKnob(v.lfo1(), Lfo::PRate);
    ImGui::SameLine();
    ui::paramKnob(v.lfo1(), Lfo::PDepth);
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::SameLine();
    ui::moduleCard("LFO 2 cutoff/vol", col.env, ImVec2(280, 180));
    bool l2 = v.lfo2().param(Lfo::POn) >= 0.5f;
    if (ui::toggle("On##l2", &l2)) v.lfo2().setParam(Lfo::POn, l2 ? 1.f : 0.f);
    ui::paramKnob(v.lfo2(), Lfo::PRate);
    ImGui::SameLine();
    ui::paramKnob(v.lfo2(), Lfo::PDepth);
    ImGui::SameLine();
    ui::paramKnob(v.lfo2(), Lfo::PVolDepth);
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
    bool legato = v.legato();
    if (ImGui::Checkbox("Legato", &legato)) v.setLegato(legato);
    float glide = v.glideSec();
    ImGui::SetNextItemWidth(80);
    if (ImGui::SliderFloat("Glide", &glide, 0.f, 2.f, "%.2f s")) v.setGlide(glide);
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::SameLine();
    ui::moduleCard("Clock / Arp", col.env, ImVec2(280, 220));
    float bpm = engine.clock().bpm();
    if (ImGui::SliderFloat("BPM", &bpm, 40.f, 240.f, "%.0f")) engine.clock().setBpm(bpm);
    bool play = engine.clock().playing();
    if (ui::toggle("Play", &play)) engine.clock().setPlaying(play);
    bool arpOn = v.arp().on();
    if (ui::toggle("Arp", &arpOn)) v.arp().setOn(arpOn);
    int pat = v.arp().pattern();
    const char* pats[] = {"Up", "Down", "UpDown", "Random", "AsPlayed"};
    if (ui::modeButtons("arpP", &pat, pats, 5)) v.arp().setPattern(pat);
    int oct = v.arp().octaves();
    if (ImGui::SliderInt("Octaves", &oct, 1, 4)) v.arp().setOctaves(oct);
    bool holdArp = v.arp().hold();
    if (ui::toggle("Hold", &holdArp)) v.arp().setHold(holdArp);
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::SameLine();
    ui::moduleCard("Sequencer", col.filter, ImVec2(360, 220));
    bool seqOn = v.seq().on();
    if (ui::toggle("On##seq", &seqOn)) v.seq().setOn(seqOn);
    int len = v.seq().length();
    if (ImGui::SliderInt("Length", &len, 1, 32)) v.seq().setLength(len);
    ImGui::Text("Step %d", v.seq().position() + 1);
    for (int s = 0; s < std::min(len, 16); ++s) {
        if (s) ImGui::SameLine();
        auto& st = v.seq().step(s);
        char id[16];
        std::snprintf(id, sizeof(id), "%d", s + 1);
        if (st.on) ImGui::PushStyleColor(ImGuiCol_Button, col.accent);
        if (ImGui::SmallButton(id)) st.on = !st.on;
        if (st.on) ImGui::PopStyleColor();
    }
    auto& ed = v.seq().step(v.seq().position());
    int note = ed.note;
    if (ImGui::SliderInt("Note", &note, 0, 127)) ed.note = static_cast<uint8_t>(note);
    int vel = ed.vel;
    if (ImGui::SliderInt("Vel", &vel, 1, 127)) ed.vel = static_cast<uint8_t>(vel);
    ImGui::SliderFloat("Gate", &ed.gate, 0.05f, 1.f, "%.2f");
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::Separator();
    ui::moduleCard("Effects", col.fx, ImVec2(720, 90));
    auto fxOn = [](auto& fx, const char* lab) {
        bool on = fx.param(0) >= 0.5f;
        if (ui::toggle(lab, &on)) fx.setParam(0, on ? 1.f : 0.f);
        ImGui::SameLine();
    };
    fxOn(v.dist(), "Dist");
    fxOn(v.crush(), "Crush");
    fxOn(v.comp(), "Comp");
    fxOn(v.eq(), "EQ");
    fxOn(v.chorus(), "Chorus");
    fxOn(v.flanger(), "Flange");
    fxOn(v.phaser(), "Phaser");
    fxOn(v.tremolo(), "Trem");
    fxOn(v.delay(), "Delay");
    fxOn(v.reverb(), "Rev");
    ImGui::NewLine();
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
    ui::plotSpectrum(hold, holdN, ImVec2(340, 60));
    ui::levelMeter(linToDb(engine.outputPeak()), ImVec2(200, 16));
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::TextDisabled("Keys: Z X C V B N M  C4–B4   ,/. octave   Space play/stop   Q panic   double-click knob = default");
    ImGui::End();
}

}  // namespace synth
