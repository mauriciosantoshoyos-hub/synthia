// SPDX-License-Identifier: GPL-3.0-or-later
#include "app.h"

#include "core/dsp.h"
#include "graphs.h"
#include "modules/oscillator.h"
#include "presets/preset_store.h"
#include "theme.h"
#include "widgets.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace synth {
namespace {

float gHold[1024]{};
int gHoldN = 256;

void oscPreview(Oscillator& osc, std::vector<float>& buf) {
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

void noisePreview(int color, std::vector<float>& buf) {
    buf.resize(256);
    uint32_t rng = 2463534242u;
    float b = 0.f;
    for (int i = 0; i < 256; ++i) {
        rng = rng * 1664525u + 1013904223u;
        const float w = static_cast<float>(rng) / 4294967295.f * 2.f - 1.f;
        if (color == 1) {
            b = 0.97f * b + 0.03f * w;
            buf[static_cast<size_t>(i)] = clampf(b * 3.5f, -1.f, 1.f);
        } else if (color == 2) {
            b = 0.995f * b + 0.005f * w;
            buf[static_cast<size_t>(i)] = clampf(b * 8.f, -1.f, 1.f);
        } else {
            buf[static_cast<size_t>(i)] = w * 0.55f;
        }
    }
}

const char* noteName(int n) {
    static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    static char buf[8];
    n = std::clamp(n, 0, 127);
    std::snprintf(buf, sizeof(buf), "%s%d", names[n % 12], n / 12 - 1);
    return buf;
}

std::filesystem::path presetDir() {
    if (const char* home = std::getenv("HOME"))
        return std::filesystem::path(home) / ".local/share/synth/presets";
    return "presets";
}

PresetStore& presets() {
    static PresetStore store;
    static bool ready = false;
    if (!ready) {
        if (const char* d = std::getenv("SYNTH_PRESET_DIR")) store.addSearchPath(d);
        store.addSearchPath("presets");
        store.addSearchPath(presetDir());
        store.scan();
        ready = true;
    }
    return store;
}

ImVec2 midL(ImVec2 p, ImVec2 s) { return ImVec2(p.x, p.y + s.y * 0.5f); }
ImVec2 midR(ImVec2 p, ImVec2 s) { return ImVec2(p.x + s.x, p.y + s.y * 0.5f); }
ImVec2 midT(ImVec2 p, ImVec2 s) { return ImVec2(p.x + s.x * 0.5f, p.y); }
ImVec2 midB(ImVec2 p, ImVec2 s) { return ImVec2(p.x + s.x * 0.5f, p.y + s.y); }

float textW(const char* s) { return ImGui::CalcTextSize(s).x; }

float btnW(const char* s) {
    const ImVec2 pad = ImGui::GetStyle().FramePadding;
    return textW(s) + pad.x * 2.f;
}

void continueRow(float nextW) {
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float maxX = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    if (ImGui::GetItemRectMax().x + spacing + nextW <= maxX) ImGui::SameLine();
}

void drawAppearance(HostUi* ui) {
    if (!ui) return;
    ImGuiIO& io = ImGui::GetIO();
    if (!io.WantTextInput && io.KeyCtrl) {
        if (ImGui::IsKeyPressed(ImGuiKey_Equal) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd)) {
            if (ui->prefs.bumpFont(1)) ui->rebuildFont = ui->savePrefs = true;
        } else if (ImGui::IsKeyPressed(ImGuiKey_Minus) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract)) {
            if (ui->prefs.bumpFont(-1)) ui->rebuildFont = ui->savePrefs = true;
        } else if (ImGui::IsKeyPressed(ImGuiKey_0, false) || ImGui::IsKeyPressed(ImGuiKey_Keypad0, false)) {
            if (ui->prefs.resetFont()) ui->rebuildFont = ui->savePrefs = true;
        }
    }
    if (ui->rebuildFont) theme::apply(ui->prefs.dark, ui->prefs.fontSize);

    continueRow(textW("Font") + btnW("A−") + btnW("A+") + btnW("Reset") + btnW("Dark") + btnW("Light") + 48.f);
    ImGui::TextDisabled("Font");
    continueRow(btnW("A−"));
    ImGui::BeginDisabled(ui->prefs.fontSize <= UiPrefs::kFontMin);
    if (ImGui::Button("A−")) {
        if (ui->prefs.bumpFont(-1)) ui->rebuildFont = ui->savePrefs = true;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Decrease UI font by 1 point (Ctrl+-)");
    continueRow(btnW("A+"));
    ImGui::BeginDisabled(ui->prefs.fontSize >= UiPrefs::kFontMax);
    if (ImGui::Button("A+")) {
        if (ui->prefs.bumpFont(1)) ui->rebuildFont = ui->savePrefs = true;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Increase UI font by 1 point (Ctrl+=)");
    continueRow(btnW("Reset"));
    if (ImGui::Button("Reset")) {
        if (ui->prefs.resetFont()) ui->rebuildFont = ui->savePrefs = true;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Restore default font size (Ctrl+0)");
    continueRow(btnW("Dark") + btnW("Light") + 8.f);
    int mode = ui->prefs.dark ? 0 : 1;
    const char* modes[] = {"Dark", "Light"};
    if (ui::modeButtons("theme", &mode, modes, 2)) {
        ui->prefs.dark = mode == 0;
        theme::apply(ui->prefs.dark, ui->prefs.fontSize);
        ui->savePrefs = true;
    }
}

void drawTopBar(AudioEngine& engine, HostAudio* audio, HostUi* ui) {
    auto& store = presets();
    const auto& col = theme::colors();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col.bar);
    ImGui::BeginChild("top", ImVec2(0, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::TextUnformatted("Synth");
    continueRow(ImGui::GetFrameHeight());
    if (ImGui::ArrowButton("##prev", ImGuiDir_Left)) store.prev(engine);
    continueRow(160.f);
    ImGui::SetNextItemWidth(160);
    int pi = store.index();
    std::vector<const char*> items;
    items.reserve(store.names().size());
    for (const auto& n : store.names()) items.push_back(n.c_str());
    if (!items.empty() &&
        ImGui::Combo("##preset", &pi, items.data(), static_cast<int>(items.size()))) {
        store.load(engine, store.names()[static_cast<size_t>(pi)]);
    }
    continueRow(ImGui::GetFrameHeight());
    if (ImGui::ArrowButton("##next", ImGuiDir_Right)) store.next(engine);
    continueRow(btnW("Save"));
    if (ImGui::Button("Save")) store.save(engine, store.current(), presetDir());
    continueRow(btnW("Save as..."));
    if (ImGui::Button("Save as...")) ImGui::OpenPopup("saveas");
    continueRow(btnW("Rename"));
    if (ImGui::Button("Rename")) ImGui::OpenPopup("rename");
    continueRow(btnW("Delete"));
    if (ImGui::Button("Delete")) ImGui::OpenPopup("delete");
    continueRow(textW("Voices") + 52.f);
    ImGui::TextDisabled("Voices");
    continueRow(44.f);
    int vc = engine.voices().voiceCount();
    ImGui::SetNextItemWidth(44);
    if (ImGui::SliderInt("##vc", &vc, 1, 8, "%d")) engine.voices().setVoiceCount(vc);
    for (int i = 0; i < engine.voices().voiceCount(); ++i) {
        char lab[48];
        std::snprintf(lab, sizeof(lab), "Voice %d · ch %d", i + 1, i + 1);
        continueRow(btnW(lab));
        const bool sel = engine.voices().selectedIndex() == i;
        if (sel) {
            ImGui::PushStyleColor(ImGuiCol_Button, col.accent);
            ImGui::PushStyleColor(ImGuiCol_Text, col.onAccent);
        }
        if (ImGui::Button(lab)) engine.voices().setSelected(i);
        if (sel) ImGui::PopStyleColor(2);
    }

    ImGui::NewLine();
    ImGui::TextDisabled("Rate  %.0f Hz   Buffer %d   ·  %.1f ms",
                        static_cast<double>(engine.sampleRate()), engine.blockSize(),
                        static_cast<double>(engine.latencyMs()));
    continueRow(70.f);
    bool par = engine.voices().parallel();
    if (ImGui::Checkbox("Auto", &par)) engine.voices().setParallel(par);
    continueRow(textW("Output") + 8.f);
    ImGui::TextDisabled("Output");
    if (audio && !audio->devices.empty()) {
        std::vector<const char*> devs;
        devs.reserve(audio->devices.size());
        for (const auto& n : audio->devices) devs.push_back(n.c_str());
        continueRow(220.f);
        ImGui::SetNextItemWidth(220);
        if (ImGui::Combo("##outdev", &audio->index, devs.data(), static_cast<int>(devs.size())))
            audio->requestOpen = true;
        continueRow(btnW("Refresh"));
        if (ImGui::Button("Refresh")) audio->requestRefresh = true;
        continueRow(std::max(80.f, textW(audio->status.c_str())));
        if (audio->running)
            ImGui::TextDisabled("%s", audio->status.c_str());
        else if (!audio->status.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, col.error);
            ImGui::TextUnformatted(audio->status.c_str());
            ImGui::PopStyleColor();
        }
    } else {
        continueRow(textW("no audio"));
        ImGui::TextDisabled("no audio");
    }
    continueRow(btnW("Panic"));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.18f, 0.22f, 1.f));
    if (ImGui::Button("Panic")) engine.panic();
    ImGui::PopStyleColor();
    drawAppearance(ui);

    static char nameBuf[64]{};
    if (ImGui::BeginPopup("saveas")) {
        ImGui::InputText("Name", nameBuf, sizeof(nameBuf));
        if (ImGui::Button("Save") && nameBuf[0]) {
            store.save(engine, nameBuf, presetDir());
            store.scan();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopup("rename")) {
        ImGui::InputText("New name", nameBuf, sizeof(nameBuf));
        if (ImGui::Button("Rename") && nameBuf[0]) {
            store.rename(store.current(), nameBuf);
            store.scan();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopup("delete")) {
        ImGui::Text("Delete preset \"%s\"?", store.current().c_str());
        if (ImGui::Button("Delete")) {
            store.remove(store.current());
            store.scan();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void drawMidiBar(AudioEngine& engine) {
    Voice& v = engine.voices().selected();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::colors().bar);
    ImGui::BeginChild("midi", ImVec2(0, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::TextDisabled("MIDI input · shared");
    continueRow(textW("Device") + 148.f);
    ImGui::TextUnformatted("Device");
    continueRow(180.f);
    ImGui::SetNextItemWidth(180);
    int dev = 0;
    const char* devices[] = {"Virtual keyboard"};
    ImGui::Combo("##dev", &dev, devices, 1);
    continueRow(textW("Routing") + 160.f);
    ImGui::TextUnformatted("Routing");
    continueRow(160.f);
    int rt = engine.voices().routing() == Routing::RoundRobin ? 1 : 0;
    const char* rts[] = {"By MIDI channel", "Round robin"};
    ImGui::SetNextItemWidth(160);
    if (ImGui::Combo("##rt", &rt, rts, 2))
        engine.voices().setRouting(rt ? Routing::RoundRobin : Routing::ByChannel);
    continueRow(textW("Pitch bend") + 98.f);
    ImGui::TextUnformatted("Pitch bend");
    continueRow(90.f);
    float br = v.bendRange();
    ImGui::SetNextItemWidth(90);
    if (ImGui::SliderFloat("##br", &br, 0.f, 12.f, "%.0f st")) v.setBendRange(br);
    continueRow(textW("Last note: C#4") + 8.f);
    ImGui::TextDisabled("Last note: %s", noteName(60));
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void drawArpSeq(AudioEngine& engine, Voice& v) {
    const auto& col = theme::colors();
    const float w = ImGui::GetContentRegionAvail().x;
    const float gap = 16.f;
    ui::beginCard("arp", ImVec2(w * 0.34f, 0.f), col.env);
    bool arpOn = v.arp().on();
    ui::cardTitle("Arpeggiator", &arpOn);
    if (arpOn != v.arp().on()) v.arp().setOn(arpOn);
    int pat = v.arp().pattern();
    const char* pats[] = {"Up", "Down", "Up-down", "Random", "As played"};
    if (ui::modeButtons("arpP", &pat, pats, 5)) v.arp().setPattern(pat);
    int oct = v.arp().octaves();
    ImGui::SetNextItemWidth(80);
    if (ImGui::SliderInt("Octaves", &oct, 1, 4)) v.arp().setOctaves(oct);
    continueRow(80.f);
    bool hold = v.arp().hold();
    if (ImGui::Checkbox("Hold", &hold)) v.arp().setHold(hold);
    ui::endCard();

    continueRow(w * 0.66f);
    ui::beginCard("seq", ImVec2(w * 0.66f - gap, 0.f), col.filter);
    bool seqOn = v.seq().on();
    ui::cardTitle("Sequencer", &seqOn);
    if (seqOn != v.seq().on()) v.seq().setOn(seqOn);
    bool play = engine.clock().playing();
    if (ui::onOff("play", &play)) engine.clock().setPlaying(play);
    continueRow(140.f);
    float bpm = engine.clock().bpm();
    ImGui::SetNextItemWidth(90);
    if (ImGui::SliderFloat("BPM", &bpm, 40.f, 240.f, "%.0f")) engine.clock().setBpm(bpm);
    continueRow(130.f);
    int len = v.seq().length();
    ImGui::SetNextItemWidth(70);
    if (ImGui::SliderInt("Length", &len, 1, 32)) v.seq().setLength(len);
    continueRow(200.f);
    int dir = v.seq().direction();
    const char* dirs[] = {"Forward", "Reverse", "Ping-pong", "Random"};
    ImGui::SetNextItemWidth(110);
    if (ImGui::Combo("Direction", &dir, dirs, 4)) v.seq().setDirection(dir);

    static int edit = 0;
    const int show = std::min(len, 32);
    for (int s = 0; s < show; ++s) {
        const float stepW = ImGui::GetFrameHeight() + 14.f;
        if (s) continueRow(stepW);
        auto& st = v.seq().step(s);
        char id[16];
        std::snprintf(id, sizeof(id), "%s##s%d", st.on ? noteName(st.note) : "·", s);
        if (st.on) {
            ImGui::PushStyleColor(ImGuiCol_Button, col.accent);
            ImGui::PushStyleColor(ImGuiCol_Text, col.onAccent);
        }
        if (s == v.seq().position()) ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 2.f);
        if (ImGui::Button(id, ImVec2(ImGui::GetFrameHeight() + 14.f, ImGui::GetFrameHeight()))) {
            if (ImGui::GetIO().KeyShift)
                st.on = !st.on;
            else
                edit = s;
        }
        if (s == v.seq().position()) ImGui::PopStyleVar();
        if (st.on) ImGui::PopStyleColor(2);
    }
    edit = std::clamp(edit, 0, len - 1);
    auto& ed = v.seq().step(edit);
    ImGui::TextDisabled("Step %d", edit + 1);
    continueRow(48.f);
    bool on = ed.on;
    if (ui::onOff("stepon", &on)) ed.on = on;
    continueRow(140.f);
    int note = ed.note;
    ImGui::SetNextItemWidth(80);
    if (ImGui::SliderInt("Note", &note, 0, 127, noteName(note))) ed.note = static_cast<uint8_t>(note);
    continueRow(140.f);
    int vel = ed.vel;
    ImGui::SetNextItemWidth(70);
    if (ImGui::SliderInt("Velocity", &vel, 1, 127)) ed.vel = static_cast<uint8_t>(vel);
    continueRow(140.f);
    ImGui::SetNextItemWidth(70);
    ImGui::SliderFloat("Gate", &ed.gate, 0.05f, 1.f, "%.2f");
    ui::endCard();
}

void drawFlow(Voice& v) {
    const auto& col = theme::colors();
    const ImU32 gold = theme::u32(col.gold);
    const ImU32 mod = theme::u32(col.mod);
    const float fs = ImGui::GetFontSize();
    const float g = std::max(36.f, fs * 2.2f);
    const float pad = 20.f;
    const ImVec2 nSz(260.f, 210.f);
    const ImVec2 oSz(260.f, 250.f);
    const ImVec2 mSz(260.f, 180.f);
    const ImVec2 fSz(260.f, 200.f);
    const ImVec2 aSz(200.f, 170.f);
    const ImVec2 fxSz(400.f, 340.f);
    const ImVec2 voSz(400.f, 220.f);
    const ImVec2 lSz(260.f, 220.f);
    const ImVec2 eSz(320.f, 220.f);
    const float x0 = pad;
    const float x1 = x0 + nSz.x + g;
    const float x2 = x1 + mSz.x + g;
    const float x3 = x2 + fSz.x + g;
    const float x4 = x3 + aSz.x + g;
    const float y0 = 28.f;
    const ImVec2 nPos(x0, y0);
    const ImVec2 oPos(x0, y0 + nSz.y + g);
    const ImVec2 mPos(x1, y0 + nSz.y * 0.35f);
    const ImVec2 lpPos(x2, y0);
    const ImVec2 hpPos(x2, y0 + fSz.y + g);
    const ImVec2 bpPos(x2, y0 + (fSz.y + g) * 2.f);
    const ImVec2 aPos(x3, hpPos.y);
    const ImVec2 fxPos(x4, y0);
    const ImVec2 voPos(x4, y0 + fxSz.y + g);
    const float yMod = std::max(oPos.y + oSz.y, bpPos.y + fSz.y) + g;
    const ImVec2 l1Pos(x0, yMod);
    const ImVec2 l2Pos(x1, yMod);
    const ImVec2 ePos(x2, yMod);
    const float contentW = x4 + fxSz.x + pad;
    const float contentH = yMod + lSz.y + pad;

    const float footer = ImGui::GetFrameHeight() * 8.f;
    const float viewH = std::max(280.f, ImGui::GetContentRegionAvail().y - footer);
    ImGui::BeginChild("flow", ImVec2(0, viewH), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    auto port = []() { return std::pair<ImVec2, ImVec2>{ui::cardScreen(), ui::cardSize()}; };

    ui::beginCard("noise", nPos, nSz, col.osc);
    auto nP = port();
    bool nOn = v.noise().param(Noise::POn) >= 0.5f;
    ui::cardTitle("Noise", &nOn);
    v.noise().setParam(Noise::POn, nOn ? 1.f : 0.f);
    int ncol = static_cast<int>(std::lround(v.noise().param(Noise::PColor)));
    const char* cols[] = {"White", "Pink", "Brown"};
    if (ui::modeButtons("ncol", &ncol, cols, 3)) v.noise().setParam(Noise::PColor, static_cast<float>(ncol));
    static std::vector<float> nbuf;
    noisePreview(ncol, nbuf);
    ui::plotWave("##nw", nbuf.data(), static_cast<int>(nbuf.size()), ImVec2(nSz.x - 28.f, 78.f));
    ui::endCard();

    ui::beginCard("osc", oPos, oSz, col.osc);
    auto oP = port();
    ui::cardTitle("Oscillator");
    int wave = static_cast<int>(std::lround(v.osc().param(Oscillator::PWave)));
    const char* waves[] = {"Sine", "Saw", "Square"};
    if (ui::modeButtons("wave", &wave, waves, 3)) v.osc().setParam(Oscillator::PWave, static_cast<float>(wave));
    static std::vector<float> waveBuf;
    oscPreview(v.osc(), waveBuf);
    ui::plotWave("##oscw", waveBuf.data(), static_cast<int>(waveBuf.size()), ImVec2(oSz.x - 28.f, 72.f));
    ui::paramKnob(v.osc(), Oscillator::POctave, 36.f);
    ImGui::SameLine();
    ui::paramKnob(v.osc(), Oscillator::PFine, 36.f);
    ui::endCard();

    ui::beginCard("mix", mPos, mSz, col.amp);
    auto mP = port();
    ui::cardTitle("Mixer");
    ui::paramKnob(v.mix(), Mixer::POsc, 40.f);
    ImGui::SameLine();
    ui::paramKnob(v.mix(), Mixer::PNoise, 40.f);
    ui::endCard();

    std::pair<ImVec2, ImVec2> lpP, hpP, bpP;
    auto filterCard = [&](const char* id, const char* plotId, const char* title, ImVec2 pos, ImVec2 sz, int type,
                          int onI, int cutI, int resI, std::pair<ImVec2, ImVec2>& saved) {
        ui::beginCard(id, pos, sz, col.filter);
        saved = port();
        bool on = v.filters().param(onI) >= 0.5f;
        ui::cardTitle(title, &on);
        v.filters().setParam(onI, on ? 1.f : 0.f);
        ui::plotFilter(plotId, type, v.filters().param(cutI), v.filters().param(resI), on, ImVec2(sz.x - 28.f, 56.f));
        ui::paramKnob(v.filters(), cutI, 34.f);
        ImGui::SameLine();
        ui::paramKnob(v.filters(), resI, 34.f);
        ui::endCard();
    };
    ImGui::SetCursorPos(ImVec2(lpPos.x, 0));
    ImGui::TextDisabled("Filters · summed ÷ N");
    filterCard("lp", "##lpF", "Low-pass", lpPos, fSz, 0, FilterBank::PLpOn, FilterBank::PLpCut, FilterBank::PLpRes,
               lpP);
    filterCard("hp", "##hpF", "High-pass", hpPos, fSz, 1, FilterBank::PHpOn, FilterBank::PHpCut, FilterBank::PHpRes,
               hpP);
    filterCard("bp", "##bpF", "Band-pass", bpPos, fSz, 2, FilterBank::PBpOn, FilterBank::PBpCut, FilterBank::PBpRes,
               bpP);

    ui::beginCard("amp", aPos, aSz, col.amp);
    auto aP = port();
    ui::cardTitle("Amp");
    ui::paramKnob(v.amp(), Amp::PGain, 40.f);
    ImGui::SameLine();
    ui::paramKnob(v.amp(), Amp::PVelSens, 40.f);
    ui::endCard();

    ui::beginCard("fxchain", fxPos, fxSz, col.fx);
    auto fxP = port();
    ui::cardTitle("Effects chain · in order");
    struct FxRow {
        const char* name;
        Effect* m;
        const char* hint;
    };
    FxRow rows[] = {
        {"1. Distortion", &v.dist(), "Drive"},
        {"2. Bitcrusher", &v.crush(), "Rate"},
        {"3. Compressor", &v.comp(), "Thresh"},
        {"4. EQ", &v.eq(), "3 band"},
        {"5. Chorus", &v.chorus(), "Rate"},
        {"6. Flanger", &v.flanger(), "Rate"},
        {"7. Phaser", &v.phaser(), "Rate"},
        {"8. Tremolo", &v.tremolo(), "Rate"},
        {"9. Delay", &v.delay(), "Time"},
        {"10. Reverb", &v.reverb(), "Decay"},
    };
    for (auto& r : rows) {
        bool on = r.m->param(0) >= 0.5f;
        ImGui::PushID(r.name);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(r.name);
        continueRow(textW(r.hint) + 56.f);
        ImGui::TextDisabled("%s", r.hint);
        continueRow(48.f);
        if (ui::onOff("##fx", &on)) r.m->setParam(0, on ? 1.f : 0.f);
        ImGui::PopID();
    }
    ui::endCard();

    ui::beginCard("vout", voPos, voSz, col.amp);
    auto voP = port();
    ui::cardTitle("Voice output");
    ui::plotScope(gHold, gHoldN, ImVec2(voSz.x - 28.f, 78.f));
    ui::plotSpectrum(gHold, gHoldN, ImVec2(voSz.x - 28.f, 56.f));
    ui::endCard();

    ui::beginCard("lfo1", l1Pos, lSz, col.env);
    auto l1P = port();
    bool l1 = v.lfo1().param(Lfo::POn) >= 0.5f;
    ui::cardTitle("LFO 1  pitch", &l1);
    v.lfo1().setParam(Lfo::POn, l1 ? 1.f : 0.f);
    int w1 = static_cast<int>(std::lround(v.lfo1().param(Lfo::PWave)));
    const char* lw[] = {"Sine", "Tri", "Square"};
    if (ui::modeButtons("l1w", &w1, lw, 3)) v.lfo1().setParam(Lfo::PWave, static_cast<float>(w1));
    ui::plotLfo("##l1p", w1, ImVec2(lSz.x - 28.f, 48.f));
    ui::paramKnob(v.lfo1(), Lfo::PRate, 34.f);
    ImGui::SameLine();
    ui::paramKnob(v.lfo1(), Lfo::PDepth, 34.f);
    ui::endCard();

    ui::beginCard("lfo2", l2Pos, lSz, col.env);
    auto l2P = port();
    bool l2 = v.lfo2().param(Lfo::POn) >= 0.5f;
    ui::cardTitle("LFO 2  cutoff, volume", &l2);
    v.lfo2().setParam(Lfo::POn, l2 ? 1.f : 0.f);
    int w2 = static_cast<int>(std::lround(v.lfo2().param(Lfo::PWave)));
    if (ui::modeButtons("l2w", &w2, lw, 3)) v.lfo2().setParam(Lfo::PWave, static_cast<float>(w2));
    ui::plotLfo("##l2p", w2, ImVec2(lSz.x - 28.f, 48.f));
    ui::paramKnob(v.lfo2(), Lfo::PRate, 32.f);
    ImGui::SameLine();
    ui::paramKnob(v.lfo2(), Lfo::PDepth, 32.f);
    ImGui::SameLine();
    ui::paramKnob(v.lfo2(), Lfo::PVolDepth, 32.f);
    ui::endCard();

    ui::beginCard("env", ePos, eSz, col.env);
    auto eP = port();
    ui::cardTitle("Envelope");
    bool legato = v.legato();
    continueRow(90.f);
    if (ImGui::Checkbox("Legato", &legato)) v.setLegato(legato);
    ui::plotAdsr(v.env().param(Envelope::PAttack), v.env().param(Envelope::PDecay),
                 v.env().param(Envelope::PSustain), v.env().param(Envelope::PRelease), ImVec2(eSz.x - 28.f, 52.f));
    ui::paramKnob(v.env(), Envelope::PAttack, 32.f);
    ImGui::SameLine();
    ui::paramKnob(v.env(), Envelope::PDecay, 32.f);
    ImGui::SameLine();
    ui::paramKnob(v.env(), Envelope::PSustain, 32.f);
    ImGui::SameLine();
    ui::paramKnob(v.env(), Envelope::PRelease, 32.f);
    ui::endCard();

    ui::flowArrow(dl, midR(nP.first, nP.second), midL(mP.first, mP.second), gold);
    ui::flowArrow(dl, midR(oP.first, oP.second), midL(mP.first, mP.second), gold);
    ui::flowArrow(dl, midR(mP.first, mP.second), midL(lpP.first, lpP.second), gold);
    ui::flowArrow(dl, midR(mP.first, mP.second), midL(hpP.first, hpP.second), gold);
    ui::flowArrow(dl, midR(mP.first, mP.second), midL(bpP.first, bpP.second), gold);
    ui::flowArrow(dl, midR(lpP.first, lpP.second), midL(aP.first, aP.second), gold);
    ui::flowArrow(dl, midR(hpP.first, hpP.second), midL(aP.first, aP.second), gold);
    ui::flowArrow(dl, midR(bpP.first, bpP.second), midL(aP.first, aP.second), gold);
    ui::flowArrow(dl, midR(aP.first, aP.second), midL(fxP.first, fxP.second), gold);
    ui::flowArrow(dl, midB(fxP.first, fxP.second), midT(voP.first, voP.second), gold);
    ui::flowArrow(dl, midT(l1P.first, l1P.second), midB(oP.first, oP.second), mod, true);
    ui::flowArrow(dl, midT(l2P.first, l2P.second), midB(hpP.first, hpP.second), mod, true);
    ui::flowArrow(dl, midR(eP.first, eP.second), midB(aP.first, aP.second), mod, true);

    ImGui::SetCursorPos(ImVec2(contentW, contentH));
    ImGui::Dummy(ImVec2(1, 1));
    ImGui::EndChild();
}

void fillFxCurve(float* y, int n, int kind, Voice& v) {
    for (int i = 0; i < n; ++i) {
        const float t = n > 1 ? static_cast<float>(i) / static_cast<float>(n - 1) : 0.f;
        float x = t * 2.f - 1.f;
        float o = 0.f;
        switch (kind) {
            case 0: {  // dist
                const float d = 1.f + v.dist().param(DistortionFx::PDrive) * 8.f;
                o = std::tanh(x * d);
                break;
            }
            case 1: {  // crush stepped sine
                const float bits = std::max(2.f, v.crush().param(BitcrusherFx::PBits));
                const float steps = std::pow(2.f, bits - 1.f);
                const float s = std::sin(t * 6.28318530718f);
                o = std::round(s * steps) / steps;
                break;
            }
            case 2: {  // compressor transfer
                const float th = v.comp().param(CompressorFx::PThresh);
                const float ratio = std::max(1.f, v.comp().param(CompressorFx::PRatio));
                const float inDb = -60.f + t * 60.f;
                float out = inDb;
                if (inDb > th) out = th + (inDb - th) / ratio;
                o = (out + 60.f) / 60.f;
                break;
            }
            case 3: {  // eq magnitude sketch
                const float f = 20.f * std::pow(1000.f, t);
                auto bump = [](float f, float c, float g, float q) {
                    const float w = std::log2(std::max(f, 20.f) / std::max(c, 20.f));
                    return g * std::exp(-q * w * w);
                };
                o = 0.5f + bump(f, v.eq().param(EqFx::PLoF), v.eq().param(EqFx::PLoG) / 24.f, 1.2f) +
                    bump(f, v.eq().param(EqFx::PMidF), v.eq().param(EqFx::PMidG) / 24.f,
                         v.eq().param(EqFx::PMidQ)) +
                    bump(f, v.eq().param(EqFx::PHiF), v.eq().param(EqFx::PHiG) / 24.f, 1.2f);
                break;
            }
            case 4:
            case 5:
            case 6:
                o = std::sin(t * 6.28318530718f);
                break;
            case 7:
                o = 0.5f + 0.5f * std::sin(t * 6.28318530718f * 4.f);
                if (v.tremolo().param(TremoloFx::PShape) > 0.5f) o = o > 0.5f ? 1.f : 0.f;
                break;
            case 8: {
                const float fb = v.delay().param(DelayFx::PFb);
                o = std::exp(-t * 6.f * (1.1f - fb));
                break;
            }
            default:
                o = std::exp(-t * (0.4f + 2.f / std::max(v.reverb().param(ReverbFx::PDecay), 0.2f)));
                break;
        }
        y[i] = o;
    }
}

void drawEffects(Voice& v) {
    const auto& col = theme::colors();
    ImGui::TextDisabled("Effect controls");
    const float avail = ImGui::GetContentRegionAvail().x;
    const float cw = (avail - 16.f) / 3.f;
    const ImVec2 csz(cw, 210);

    auto fxCard = [&](const char* id, const char* plotId, const char* title, Effect& m, int kind) {
        ui::beginCard(id, csz, col.fx);
        bool on = m.param(0) >= 0.5f;
        ui::cardTitle(title, &on);
        m.setParam(0, on ? 1.f : 0.f);
        float y[96];
        fillFxCurve(y, 96, kind, v);
        if (kind == 8 || kind == 9 || kind == 1)
            ui::plotBars(plotId, y, kind == 1 ? 32 : 24, ImVec2(cw - 20, 70), 1.1f);
        else
            ui::plotCurve(plotId, y, 96, ImVec2(cw - 20, 70), kind == 2 || kind == 3 ? 0.f : -1.15f, 1.15f);
        int n = 0;
        m.paramTable(n);
        int shown = 0;
        for (int i = 1; i < n && shown < 4; ++i) {
            if (shown) ImGui::SameLine();
            ui::paramKnob(m, i, 34.f);
            ++shown;
        }
        ui::endCard();
    };

    fxCard("d1", "##p1", "1. Distortion", v.dist(), 0);
    ImGui::SameLine();
    fxCard("d2", "##p2", "2. Bitcrusher", v.crush(), 1);
    ImGui::SameLine();
    fxCard("d3", "##p3", "3. Compressor", v.comp(), 2);
    fxCard("d4", "##p4", "4. EQ", v.eq(), 3);
    ImGui::SameLine();
    fxCard("d5", "##p5", "5. Chorus", v.chorus(), 4);
    ImGui::SameLine();
    fxCard("d6", "##p6", "6. Flanger", v.flanger(), 5);
    fxCard("d7", "##p7", "7. Phaser", v.phaser(), 6);
    ImGui::SameLine();
    fxCard("d8", "##p8", "8. Tremolo", v.tremolo(), 7);
    ImGui::SameLine();
    fxCard("d9", "##p9", "9. Delay", v.delay(), 8);
    fxCard("d10", "##p10", "10. Reverb", v.reverb(), 9);
}

void drawMixer(AudioEngine& engine) {
    auto& mix = engine.voices().mixer();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::colors().bar);
    ImGui::BeginChild("fmix", ImVec2(0, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::TextUnformatted("Final mixer");
    for (int i = 0; i < engine.voices().voiceCount(); ++i) {
        ImGui::PushID(i);
        continueRow(200.f);
        ImGui::BeginGroup();
        ImGui::TextDisabled("Voice %d", i + 1);
        float db = mix.voiceLevelDb(i);
        ImGui::SetNextItemWidth(80);
        if (ImGui::SliderFloat("##db", &db, -24.f, 6.f, "%.0f dB")) mix.setVoiceLevelDb(i, db);
        ImGui::SameLine();
        float pan = mix.voicePan(i);
        ImGui::SetNextItemWidth(56);
        if (ImGui::SliderFloat("##pan", &pan, -1.f, 1.f, "L/R")) mix.setVoicePan(i, pan);
        ImGui::EndGroup();
        ImGui::PopID();
    }
    continueRow(280.f);
    float md = mix.masterDb();
    ImGui::SetNextItemWidth(160);
    if (ImGui::SliderFloat("Master", &md, -24.f, 6.f, "%.0f dB")) mix.setMasterDb(md);
    continueRow(200.f);
    ui::levelMeter(linToDb(engine.outputPeak()), ImVec2(180, ImGui::GetFrameHeight()));
    continueRow(70.f);
    if (mix.limiting()) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().accent);
        ImGui::TextUnformatted("Limiter");
        ImGui::PopStyleColor();
    } else {
        ImGui::TextDisabled("Limiter");
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

}  // namespace

void drawApp(AudioEngine& engine, HostAudio* audio, HostUi* ui) {
    Voice& v = engine.voices().selected();
    int n = 0;
    float s = 0.f;
    while (n < 1024 && engine.scope().pop(s)) gHold[n++] = s;
    if (n > 0) gHoldN = n;

    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::Begin("Synth", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysVerticalScrollbar);

    drawTopBar(engine, audio, ui);
    drawMidiBar(engine);
    ImGui::Text("Voice %d · MIDI channel %d", engine.voices().selectedIndex() + 1,
                engine.voices().selectedIndex() + 1);
    ImGui::SameLine();
    ImGui::TextDisabled("Each voice has its own settings");
    drawArpSeq(engine, v);
    drawFlow(v);
    ImGui::TextDisabled("solid gold = audio    dashed green = modulation");
    ImGui::SetNextItemOpen(false, ImGuiCond_FirstUseEver);
    if (ImGui::CollapsingHeader("Effect controls")) drawEffects(v);
    drawMixer(engine);
    ImGui::TextDisabled("Keys: Z X C V B N M  C4–B4    ,/. octave    Space play/stop    Q panic    "
                        "double-click knob = default");
    ImGui::End();
}

}  // namespace synth
