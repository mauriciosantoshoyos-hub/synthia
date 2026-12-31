// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/mic_panel.h"
#include "gui/cards.h"

#include "core/param_text.h"
#include "gui/analysis.h"
#include "gui/keys.h"
#include "gui/tracks.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace synth::ui {
namespace {

constexpr std::size_t kPoints = 160;
using Points = std::array<float, kPoints>;

/// Sample `f` at evenly spaced positions from 0 to 1.
Points sampled(const std::function<float(float)>& f) {
    Points y{};
    for (std::size_t i = 0; i < kPoints; ++i) y[i] = f(static_cast<float>(i) / static_cast<float>(kPoints - 1));
    return y;
}

float hzAt(float t) { return logLerp(20.f, 20000.f, t); }
constexpr std::array<float, 3> kDecades{0.23299f, 0.56632f, 0.89966f};  // 100 Hz, 1 kHz and 10 kHz

void powerSwitch(const Style& s, ParamOwner& owner) {
    titleRight(2.7f * s.px);
    toggle(s, owner, 0);
}

ImVec2 graphSize(float height) { return ImVec2(ImGui::GetContentRegionAvail().x, height); }

// --- Notes -------------------------------------------------------------------------------------

void arpeggiatorCard(const Style& s, ImVec2 origin, const Box& box, Arpeggiator& arp) {
    beginCard(s, "arp", origin, box, CardKind::Note, "Arpeggiator", arp.on());
    explainWindow(s, "arp");
    powerSwitch(s, arp);
    choices(s, arp, Arpeggiator::PPattern);
    knobs(s, arp, {Arpeggiator::PRate, Arpeggiator::POctaves, Arpeggiator::PGate, Arpeggiator::PSwing});
    ImGui::SameLine();
    ImGui::BeginGroup();
    const bool hold = arp.flag(Arpeggiator::PHold);
    if (button(s, "Hold", hold)) arp.setParam(Arpeggiator::PHold, hold ? 0.f : 1.f);
    hint("Keep playing the last chord after you let go of the keys.");
    mappable(s, arp, Arpeggiator::PHold);
    choiceMenu(s, "", arp, Arpeggiator::PChord, 7.f);
    hint("Build a chord on every note, so that single notes can be arpeggiated: one key, or each step of the sequencer.\n\n"
         "To hear more of each chord, choose a slower Rate on the sequencer than here.");
    ImGui::EndGroup();
    endCard();
}

/// Report whether keys fill the steps one after the other now, because the sequencer stands still.
bool enteringSteps(const Sequencer& seq) { return seq.recording() && seq.position() < 0; }

/// Rows of the step grid: one for each note that the track plays, and those beyond that still have notes.
int shownRows(Track& v) { return std::max(v.noteCount(), v.seq().usedRows()); }

std::string placeText(int step, int row, int rows) {
    return "Step " + std::to_string(step + 1) + (rows > 1 ? ", row " + std::to_string(row + 1) : "");
}

/// A note in a row that the track has no note for: grey, silent and kept.
void restingStep(const Style& s, const SeqStep& step, int i, int row, ImVec2 size) {
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + size.x, p.y + size.y);
    ImGui::Dummy(size);
    explain(s, "steps." + std::to_string(i + 1));
    hint(placeText(i, row, kSeqRows) + (step.on ? ": " + noteName(step.note) : "") +
         "\n\nSilent, because this track plays fewer notes at once. Set Notes to " + std::to_string(row + 1) +
         " or more to hear this row again.");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float round = 0.25f * s.px;
    if (!step.on) return dl->AddRect(p, q, packColor(s.theme.muted, 0.25f), round);
    dl->AddRectFilled(p, q, packColor(s.theme.muted, 0.3f), round);
    textAt(s.small, ImVec2(p.x, p.y + (size.y - s.small->FontSize) * 0.5f), size.x, 0.5f, packColor(s.theme.muted), noteName(step.note));
}

/// One step of the grid.
/// @param under Tells which step is at a place on the screen.
void stepButton(const Style& s, PanelState& state, Sequencer& seq, int track, int i, int row, int rows, ImVec2 size,
                const std::function<int(ImVec2)>& under) {
    const Theme& t = s.theme;
    const bool entering = enteringSteps(seq);
    SeqStep step = seq.step(i, row);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(row * kSeqSteps + i);
    ImGui::InvisibleButton("step", size);
    ImGuiStorage* store = ImGui::GetStateStorage();
    const ImGuiID id = ImGui::GetItemID();
    if (ImGui::IsItemActivated()) {
        state.editStep = i;
        state.editRow = row;
        seq.setCursor(i);
        store->SetInt(id, step.note);
        state.stepDrag = PanelState::StepDrag::None;
    }
    // Dragging a step up or down changes its note, and dragging it sideways moves it. A click switches it.
    using Drag = PanelState::StepDrag;
    const bool dragging = ImGui::IsItemActive() && ImGui::IsMouseDragging(0);
    if (dragging && state.stepDrag == Drag::None) {
        const ImVec2 d = ImGui::GetMouseDragDelta(0);
        state.stepDrag = step.on && std::fabs(d.x) > std::fabs(d.y) ? Drag::Move : Drag::Note;
        if (state.stepDrag == Drag::Note && !step.on) {
            seq.toggleStep(i, row);
            step = seq.step(i, row);
            store->SetInt(id, step.note);
        }
    }
    const bool moving = state.stepDrag == Drag::Move && (dragging || ImGui::IsItemDeactivated());
    if (moving) state.dropStep = under(ImGui::GetMousePos());
    if (moving && ImGui::IsItemDeactivated()) {
        seq.moveStep(i, state.dropStep, ImGui::GetIO().KeyCtrl, row);
        state.editStep = state.dropStep;
        seq.setCursor(state.dropStep);
        state.stepDrag = Drag::None;
        step = seq.step(i, row);
    }
    if (dragging && state.stepDrag == Drag::Note) {
        const int moved = static_cast<int>(-ImGui::GetMouseDragDelta(0).y / (0.5f * s.px));
        step.note = static_cast<uint8_t>(std::clamp(store->GetInt(id) + moved, 0, 127));
        seq.setStep(i, step, row);
    } else if (ImGui::IsItemDeactivated() && ImGui::IsItemHovered() && !entering &&
               std::fabs(ImGui::GetIO().MouseDragMaxDistanceSqr[0]) < ImGui::GetIO().MouseDragThreshold *
                                                                          ImGui::GetIO().MouseDragThreshold) {
        seq.toggleStep(i, row);
        step = seq.step(i, row);
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        state.editStep = i;
        state.editRow = row;
    }
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
    hint(placeText(i, row, rows) + (step.on ? ": " + noteName(step.note) : ": rest") +
         (entering ? "\n\nClick: record from here on\nDrag up or down: change the note\nDrag sideways: move it to another step (" SYNTH_CTRL ": copy)"
                   : "\n\nClick: on or off\nDrag up or down: change the note\nDrag sideways: move it to another step (" SYNTH_CTRL ": copy)\nRight-click: select without changing it"));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q(p.x + size.x, p.y + size.y);
    const float round = 0.25f * s.px;
    const bool beat = i % 4 == 0;
    dl->AddRectFilled(p, q, packColor(hot || (beat && !step.on) ? t.controlHover : t.control), round);
    if (step.on) {
        // A step on its way somewhere else fades where it was.
        dl->AddRectFilled(p, q, packColor(t.accent, moving && state.dropStep != i && !ImGui::GetIO().KeyCtrl ? 0.4f : 1.f), round);
        // The strip at the bottom shows how long the note lasts, and fades with its velocity.
        const float strip = (rows > 1 ? 0.2f : 0.28f) * s.px, inset = (rows > 1 ? 0.12f : 0.2f) * s.px;
        textAt(s.small, ImVec2(p.x, p.y + (size.y - s.small->FontSize) * (rows > 1 ? 0.2f : 0.38f)), size.x, 0.5f, packColor(t.onAccent),
               noteName(step.note));
        dl->AddRectFilled(ImVec2(p.x + 0.2f * s.px, q.y - inset - strip),
                          ImVec2(p.x + 0.2f * s.px + (size.x - 0.4f * s.px) * step.gate, q.y - inset),
                          packColor(t.onAccent, 0.25f + 0.6f * static_cast<float>(step.vel) / 127.f), strip * 0.5f);
    } else if (row == 0) {
        textAt(s.small, ImVec2(p.x, p.y + (size.y - s.small->FontSize) * 0.5f), size.x, 0.5f, packColor(t.muted),
               std::to_string(i + 1));
    }
    if (seq.position() == i) dl->AddRect(p, q, packColor(t.text), round, 0, std::max(2.f, 0.16f * s.px));
    else if (state.editStep == i && (entering || state.editRow == row))
        dl->AddRect(p, q, packColor(entering ? t.record : t.modulation), round, 0, std::max(1.5f, (entering ? 0.18f : 0.12f) * s.px));
    if (row == 0) mappable(s, "voice" + std::to_string(track + 1) + ".steps." + std::to_string(i + 1), p, q);
    else explain(s, "steps." + std::to_string(i + 1), p, q);
    ImGui::PopID();
}

void stepEditor(const Style& s, PanelState& state, Sequencer& seq, int rows) {
    static const ParamInfo note{"note", "Note", 0, 127, 60, "", ParamCurve::Linear, false, 1};
    static const ParamInfo velocity{"velocity", "Velocity", 1, 127, 100, "", ParamCurve::Linear, false, 1};
    static const ParamInfo gate{"gate", "Gate", 0.1f, 1, 0.5f, "%", ParamCurve::Linear, false};
    state.editStep = std::clamp(state.editStep, 0, seq.length() - 1);
    state.editRow = std::clamp(state.editRow, 0, rows - 1);
    const int i = state.editStep, line = state.editRow;
    const SeqStep step = seq.step(i, line);
    const auto edit = [&](auto change) {
        SeqStep next = step;
        change(next);
        seq.setStep(i, next, line);
    };
    ImGui::PushID("step editor");  // its On switch is not the sequencer's
    ImGui::AlignTextToFramePadding();
    ImGui::PushFont(s.bold);
    ImGui::TextUnformatted(placeText(i, line, rows).c_str());
    ImGui::PopFont();
    ImGui::SameLine();
    if (toggle(s, "on", step.on)) seq.toggleStep(i, line);
    const float row = em::kRow * s.px;
    flow(9.f * s.px);
    if (button(s, "−##note", false, ImVec2(row, row))) edit([](SeqStep& n) { n.note = static_cast<uint8_t>(std::max(0, n.note - 1)); });
    ImGui::SameLine(0, 0.2f * s.px);
    slider(s, {note, static_cast<float>(step.note), [&](float v) { edit([v](SeqStep& n) { n.note = static_cast<uint8_t>(v); }); }},
           4.6f * s.px, noteName(step.note));
    ImGui::SameLine(0, 0.2f * s.px);
    if (button(s, "+##note", false, ImVec2(row, row))) edit([](SeqStep& n) { n.note = static_cast<uint8_t>(std::min(127, n.note + 1)); });
    flow(8.5f * s.px);
    slider(s, {velocity, static_cast<float>(step.vel), [&](float v) { edit([v](SeqStep& n) { n.vel = static_cast<uint8_t>(v); }); }},
           8.f * s.px, "Velocity " + std::to_string(step.vel));
    flow(8.f * s.px);
    slider(s, {gate, step.gate, [&](float v) { edit([v](SeqStep& n) { n.gate = v; }); }}, 7.5f * s.px,
           step.gate >= 0.999f ? "Gate: tie" : "Gate " + paramText(gate, step.gate));
    ImGui::PopID();
}

/// Report whether anything but one track's sequencer follows the transport now.
bool othersRun(AudioEngine& engine, int track) {
    for (int v = 0; v < engine.tracks().trackCount(); ++v) {
        Track& other = engine.tracks().track(v);
        if (other.looper().on() || (v != track && other.seq().on())) return true;
    }
    return false;
}

/// Play or stop one sequencer. What the other tracks play goes on.
void playButton(const Style& s, AudioEngine& engine, Sequencer& seq, int track) {
    Clock& clock = engine.clock();
    // The transport may run while this sequencer is off. Then nothing plays here, so the button says Play.
    // With the song on it plays only where the song says so. Play means: this one, now.
    const bool song = engine.song().on(), playing = clock.playing() && seq.on() && !song;
    if (button(s, playing ? "■ Stop##play" : "▶ Play##play", playing, s.size(5.2f, em::kRow))) {
        const bool others = !song && othersRun(engine, track);
        engine.song().setOn(false);
        seq.setParam(Sequencer::POn, playing && others ? 0.f : 1.f);
        if (playing && !others) clock.setPlaying(false);
        if (!playing && others) clock.setPlaying(true);  // join the others where they are
        if (!playing && !others) clock.restart();        // or begin at step 1
    }
    explain(s, "seq.play");
    hint(playing ? "Stop this sequencer. Other tracks play on." : song ? "Play this sequencer. That switches the song off." : "Play this sequencer.");
}

/// Record keys into the steps: in rhythm while the sequencer plays, and else one step after the other.
void recordSteps(const Style& s, AudioEngine& engine, Sequencer& seq, int track) {
    const std::string id = "voice" + std::to_string(track + 1) + ".steps.";
    if (litButton(s, "● Rec##steps", seq.recording(), s.theme.record, s.theme.onRecord)) engine.recordSteps(track, !seq.recording());
    hint(!seq.recording()       ? "Record what you play into the steps.\n\nWhile it plays: each note goes to the nearest step.\n"
                                  "While it is stopped: each key, or each chord, fills one step and moves on to the next."
         : enteringSteps(seq) ? "Recording step by step. Press a key or a chord for the marked step, or Rest to leave it silent. "
                                "Press Play to record in rhythm. Click to stop recording."
                              : "Recording. Each note you play goes to the nearest step. Click to stop recording; the pattern plays on.");
    mappable(s, id + "record");
    if (!enteringSteps(seq)) return;
    ImGui::SameLine(0, 0.2f * s.px);
    if (button(s, "Rest")) seq.enterRest();
    hint("Leave this step silent and go on to the next.");
    mappable(s, id + "rest");
}

/// Empty the pattern. A pattern can be a lot of work, so until there is a new one, the button brings it back.
void clearSteps(const Style& s, PanelState& state, Sequencer& seq, int track) {
    std::vector<SeqStep>& cleared = state.clearedSteps[static_cast<std::size_t>(track)];
    const bool empty = seq.empty();
    if (empty && !cleared.empty()) {
        if (button(s, "Undo clear")) {
            seq.setSteps(cleared);
            cleared.clear();
        }
        hint("Bring the cleared steps back.");
    } else {
        if (!empty) cleared.clear();
        ImGui::BeginDisabled(empty);
        if (button(s, "Clear##steps")) {
            cleared = seq.steps();
            seq.clearSteps();
        }
        ImGui::EndDisabled();
        hint(empty ? "There are no steps to clear." : "Take all notes out of this pattern. You can undo it.");
    }
    mappable(s, "voice" + std::to_string(track + 1) + ".steps.clear");
}

void sequencerCard(const Style& s, PanelState& state, ImVec2 origin, const Box& box, int columns, Track& v,
                   AudioEngine& engine, int track) {
    Sequencer& seq = v.seq();
    beginCard(s, "seq", origin, box, CardKind::Note, "Sequencer", seq.on());
    explainWindow(s, "seq");
    ImGui::SameLine(0, 0.8f * s.px);
    playButton(s, engine, seq, track);
    ImGui::SameLine(0, 0.2f * s.px);
    recordSteps(s, engine, seq, track);
    ImGui::SameLine(0, 0.2f * s.px);
    clearSteps(s, state, seq, track);
    if (enteringSteps(seq)) {
        state.editStep = seq.cursor();
        state.editRow = 0;
    }
    powerSwitch(s, seq);

    const ParamInfo& length = seq.paramInfo(Sequencer::PLength);
    slider(s, valueOf(seq, Sequencer::PLength), 6.5f * s.px, paramText(length, seq.param(Sequencer::PLength)) + " steps");
    flow(6.8f * s.px);
    choiceMenu(s, "Rate", seq, Sequencer::PRate, 4.6f);
    flow(9.f * s.px);
    choiceMenu(s, "Order", seq, Sequencer::PDirection, 6.8f);
    flow(7.f * s.px);
    const ParamInfo& swing = seq.paramInfo(Sequencer::PSwing);
    slider(s, valueOf(seq, Sequencer::PSwing), 6.5f * s.px, "Swing " + paramText(swing, seq.param(Sequencer::PSwing)));
    flow(buttonWidth("Pattern…"));
    if (button(s, "Pattern…")) ImGui::OpenPopup("pattern");
    if (ImGui::BeginPopup("pattern")) {
        if (ImGui::MenuItem("Copy")) {
            state.copiedSteps = seq.steps();
        }
        if (ImGui::MenuItem("Paste", nullptr, false, state.copiedSteps.has_value())) seq.setSteps(*state.copiedSteps);
        ImGui::EndPopup();
    }
    hint("Copy this pattern to another track.");
    explain(s, "seq.pattern");

    // A long pattern wraps into several lines. Each line has a row for every note of the chord.
    const int playing = v.noteCount(), rows = shownRows(v), lines = (seq.length() + columns - 1) / columns;
    const float gap = kStepGap * s.px, h = stepHeight(rows) * s.px;
    const float w = (ImGui::GetContentRegionAvail().x - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
    const float lineH = static_cast<float>(rows) * (h + gap) + (rows > 1 ? kStepLineGap * s.px : 0.f);
    const ImVec2 grid = ImGui::GetCursorScreenPos();
    const auto placeOf = [&](int i, int row) {
        return ImVec2(grid.x + static_cast<float>(i % columns) * (w + gap),
                      grid.y + static_cast<float>(i / columns) * lineH + static_cast<float>(row) * (h + gap));
    };
    const auto under = [&](ImVec2 at) {
        const int column = std::clamp(static_cast<int>((at.x - grid.x) / (w + gap)), 0, columns - 1);
        const int line = std::clamp(static_cast<int>((at.y - grid.y) / lineH), 0, lines - 1);
        return std::min(line * columns + column, seq.length() - 1);
    };
    for (int row = 0; row < rows; ++row)
        for (int i = 0; i < seq.length(); ++i) {
            ImGui::SetCursorScreenPos(placeOf(i, row));
            if (row < playing) stepButton(s, state, seq, track, i, row, playing, ImVec2(w, h), under);
            else restingStep(s, seq.step(i, row), i, row, ImVec2(w, h));
        }
    if (state.stepDrag == PanelState::StepDrag::Move) {
        const ImVec2 p = placeOf(state.dropStep, state.editRow);
        ImGui::GetWindowDrawList()->AddRect(p, ImVec2(p.x + w, p.y + h), packColor(s.theme.accent), 0.25f * s.px, 0, std::max(2.f, 0.2f * s.px));
    }
    ImGui::SetCursorScreenPos(grid);
    ImGui::Dummy(ImVec2(1, stepGridHeight(lines, rows) * s.px));
    ImGui::BeginGroup();
    stepEditor(s, state, seq, playing);
    ImGui::EndGroup();
    explain(s, "step.editor");
    endCard();
}

// --- Signal flow -------------------------------------------------------------------------------

void noiseCard(const Style& s, ImVec2 origin, const Box& box, Noise& noise, int copies) {
    const bool on = noise.flag(Noise::POn);
    beginCard(s, "noise", origin, box, CardKind::Source, "Noise", on, copies);
    explainWindow(s, "noise");
    powerSwitch(s, noise);
    choices(s, noise, Noise::PColor);
    // A fresh generator with a fixed seed, so the picture stands still.
    Noise preview;
    preview.setParam(Noise::POn, 1.f);
    preview.setParam(Noise::PColor, noise.param(Noise::PColor));
    Points y{};
    AudioBlock block = monoBlock(y.data(), static_cast<int>(kPoints));
    preview.process(block, {});
    const Box a = graphFrame(s, graphSize(remainingHeight(s, 0, 0)));
    drawCurve(s, a, {y, -1.2f, 1.2f, on ? s.theme.signal : s.theme.muted});
    endCard();
}

void oscillatorCard(const Style& s, ImVec2 origin, const Box& box, Oscillator& osc, int copies) {
    beginCard(s, "osc", origin, box, CardKind::Source, "Oscillator", true, copies);
    explainWindow(s, "osc");
    choices(s, osc, Oscillator::PWave);
    const int wave = osc.choice(Oscillator::PWave);
    const Points y = sampled([&](float t) { return oscillatorSample(wave, wrap01(2.f * t), 0.012f); });
    const Box a = graphFrame(s, graphSize(remainingHeight(s, 1, em::kKnobH)));
    drawCurve(s, a, {y, -1.15f, 1.15f, s.theme.signal});
    knobs(s, osc, {Oscillator::POctave, Oscillator::PFine});
    endCard();
}

void filterCard(const Style& s, ImVec2 origin, const Box& box, FilterBank& f, FilterType type, int first) {
    const bool on = f.flag(first);
    const ParamInfo& cutoff = f.paramInfo(first + 1);
    ImGui::PushID(first);
    beginCard(s, "filter", origin, box, CardKind::Filter, f.paramInfo(first).name, on);
    explainWindow(s, type == FilterType::LowPass ? "filters.lp" : type == FilterType::HighPass ? "filters.hp" : "filters.bp");
    const float knobsW = 2 * em::kKnobW * s.px;
    const ImVec2 top = ImGui::GetWindowPos();
    const float graphW = ImGui::GetWindowWidth() - 2 * em::kPad * s.px - knobsW - 0.4f * s.px;
    ImGui::SetCursorScreenPos(ImVec2(top.x + em::kPad * s.px + graphW - 2.7f * s.px, top.y + em::kPad * s.px));
    toggle(s, f, first);
    const Points y = sampled([&](float t) {
        return linToDb(filterGain(type, hzAt(t), f.param(first + 1), f.param(first + 2)));
    });
    const Box a = graphFrame(s, ImVec2(graphW, remainingHeight(s, 0, 0)), kDecades, 24.f / 54.f);
    drawCurve(s, a, {y, -30.f, 24.f, on ? s.theme.signal : s.theme.muted, on ? -30.f : 2e9f});
    ImVec2 at(paramToKnob(cutoff, f.param(first + 1)), 0.1f + 0.8f * f.param(first + 2));
    if (dragHandle(s, "drag", a, &at, "", on)) {
        f.setParam(first + 1, knobToParam(cutoff, at.x));
        f.setParam(first + 2, (at.y - 0.1f) / 0.8f);
    }
    hint("Drag sideways for the cutoff, up and down for the resonance.");
    ImGui::SetCursorScreenPos(ImVec2(top.x + em::kPad * s.px + graphW + 0.4f * s.px,
                                     top.y + (ImGui::GetWindowHeight() - em::kKnobH * s.px) * 0.5f));
    knobs(s, f, {first + 1, first + 2});
    endCard();
    ImGui::PopID();
}

void filterGroup(const Style& s, ImVec2 origin, const SoundLayout& l, FilterBank& f, int copies) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Box& b = l.filterFrame;
    const CardColors& c = s.theme.card(CardKind::Filter);
    const ImVec2 p(origin.x + b.x, origin.y + b.y);
    dl->AddRect(p, ImVec2(p.x + b.w, p.y + b.h), packColor(c.border), 0.5f * s.px);
    explain(s, "filters", p, ImVec2(p.x + b.w, p.y + b.h));
    const float titleRoom = b.w - 9.5f * s.px - badgeWidth(s, copies), titleW = s.bold->CalcTextSizeA(s.bold->FontSize, FLT_MAX, 0.f, "Filters, in parallel").x;
    // The velocity's text needs its place too, so the title gets shorter beside a badge.
    const char* title = copies > 1 && titleW > titleRoom - 1.5f * s.px ? "Filters" : "Filters, in parallel";
    textAt(s.bold, ImVec2(p.x + 0.8f * s.px, p.y + 0.6f * s.px), titleRoom, 0.f, packColor(c.title), title);
    badge(s, ImVec2(p.x + 1.25f * s.px + s.bold->CalcTextSizeA(s.bold->FontSize, FLT_MAX, 0.f, title).x, p.y + 0.55f * s.px), copies, c.title);
    const std::string label = "Velocity " + paramText(f.paramInfo(FilterBank::PVelOct), f.param(FilterBank::PVelOct));
    textAt(s.small, ImVec2(p.x + b.w - 11.f * s.px, p.y + 0.7f * s.px), 8.6f * s.px, 1.f, packColor(s.theme.muted), label);
    ImGui::SetCursorScreenPos(ImVec2(p.x + b.w - 2.2f * s.px, p.y + 0.4f * s.px));
    miniKnob(s, valueOf(f, FilterBank::PVelOct));
    filterCard(s, origin, l.filters[0], f, FilterType::LowPass, FilterBank::PLpOn);
    filterCard(s, origin, l.filters[1], f, FilterType::HighPass, FilterBank::PHpOn);
    filterCard(s, origin, l.filters[2], f, FilterType::BandPass, FilterBank::PBpOn);
}

void lfoCard(const Style& s, const char* id, ImVec2 origin, const Box& box, Lfo& lfo, const char* title, bool volume) {
    beginCard(s, id, origin, box, CardKind::Modulator, title, lfo.on());
    explainWindow(s, id);
    powerSwitch(s, lfo);
    choices(s, lfo, Lfo::PWave);
    const int wave = lfo.choice(Lfo::PWave);
    const Points y = sampled([&](float t) { return lfoValue(wave, wrap01(2.f * t)); });
    const Box a = graphFrame(s, graphSize(remainingHeight(s, 1, em::kKnobH)));
    drawCurve(s, a, {y, -1.15f, 1.15f, lfo.on() ? s.theme.modulation : s.theme.muted});
    if (volume) knobs(s, lfo, {Lfo::PRate, Lfo::PDepth, Lfo::PVolDepth});
    else knobs(s, lfo, {Lfo::PRate, Lfo::PDepth});
    endCard();
}

void envelopeCard(const Style& s, ImVec2 origin, const Box& box, Envelope& env, NoteSettings& notes) {
    beginCard(s, "env", origin, box, CardKind::Modulator, "Envelope", true, notes.choice(NoteSettings::PNotes));
    explainWindow(s, "env");
    choices(s, notes, NoteSettings::PTrigger);
    const float attack = env.param(Envelope::PAttack), decay = env.param(Envelope::PDecay);
    const float sustain = env.param(Envelope::PSustain), release = env.param(Envelope::PRelease);
    const float held = (attack + decay) * 1.25f, total = held + release * 1.2f;
    const Points y = sampled([&](float t) { return envelopeLevel(t * total, held, attack, decay, sustain, release); });
    const std::array<float, 1> keyUp{held / total};
    const Box a = graphFrame(s, graphSize(remainingHeight(s, 1, em::kKnobH)), keyUp, -1.f);
    drawCurve(s, a, {y, 0.f, 1.08f, s.theme.modulation, 0.f});
    knobs(s, env, {Envelope::PAttack, Envelope::PDecay, Envelope::PSustain, Envelope::PRelease});
    ImGui::SameLine(0, 0);
    if (notes.flag(NoteSettings::PTrigger)) knob(s, notes, NoteSettings::PGlide);
    else knob(s, valueOf(notes, NoteSettings::PGlide), "off");  // glide needs overlapping notes that don't retrigger
    endCard();
}

struct EffectRow {
    const char* topic;  // in the help
    const char* title;
    int shownParam;  // the setting that says most about the effect
};
constexpr std::array<EffectRow, kFxCount> kEffectRows{{{"dist", "Distortion", DistortionFx::PDrive},
                                                       {"crush", "Bitcrusher", BitcrusherFx::PRate},
                                                       {"comp", "Compressor", CompressorFx::PThresh},
                                                       {"eq", "EQ", EqFx::PMidG},
                                                       {"chorus", "Chorus", ChorusFx::PRate},
                                                       {"flanger", "Flanger", FlangerFx::PRate},
                                                       {"phaser", "Phaser", PhaserFx::PRate},
                                                       {"tremolo", "Tremolo", TremoloFx::PRate},
                                                       {"delay", "Delay", DelayFx::PTime},
                                                       {"reverb", "Reverb", ReverbFx::PDecay}}};

void chainCard(const Style& s, PanelState& state, ImVec2 origin, const Box& box, Track& v) {
    beginCard(s, "chain", origin, box, CardKind::Effect, "Effects, top to bottom");
    explainWindow(s, "chain");
    const auto effects = v.effects();
    const float gap = 0.25f * s.px;
    const float h = (ImGui::GetContentRegionAvail().y - gap * (kFxCount - 1)) / kFxCount;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, gap));
    for (int i = 0; i < kFxCount; ++i) {
        Effect& fx = *effects[static_cast<std::size_t>(i)];
        const EffectRow& row = kEffectRows[static_cast<std::size_t>(i)];
        ImGui::PushID(i);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, nameW = w - 3.1f * s.px;
        if (ImGui::InvisibleButton("open", ImVec2(nameW, h))) {
            state.prefs.showEffects = true;
            state.scrollToEffect = i;
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h),
                          packColor(ImGui::IsItemHovered() ? s.theme.controlHover : s.theme.control, 0.7f), 0.3f * s.px);
        const float y = p.y + (h - s.px) * 0.5f;
        const std::string value = paramText(fx.paramInfo(row.shownParam), fx.param(row.shownParam));
        textAt(ImGui::GetFont(), ImVec2(p.x + 0.5f * s.px, y - 0.1f * s.px), nameW - 5.f * s.px, 0.f,
               packColor(fx.on() ? s.theme.text : s.theme.muted), row.title);
        textAt(s.small, ImVec2(p.x + nameW - 4.6f * s.px, y), 4.4f * s.px, 1.f, packColor(s.theme.muted), value);
        hint("Show this effect's controls.");
        explain(s, row.topic);
        ImGui::SetCursorScreenPos(ImVec2(p.x + w - 2.9f * s.px, p.y + (h - 1.45f * s.px) * 0.5f));
        toggle(s, fx, 0);
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h + gap));
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, 0));
    ImGui::PopStyleVar();
    endCard();
}

void outputCard(const Style& s, const PanelState& state, ImVec2 origin, const Box& box, float sampleRate, float peak,
                TrackOutput& output) {
    beginCard(s, "out", origin, box, CardKind::Level, "Track output");
    explainWindow(s, "out");
    const std::vector<float> recent(state.scope.begin(), state.scope.end());
    constexpr float kLevelRow = 1.6f;
    const float h = (remainingHeight(s, 1, kLevelRow) - em::kGap * s.px) * 0.5f;
    // Quiet tracks are drawn larger, or the scope would look flat; the meter shows the true level.
    const std::vector<float> wave = scopeWindow(recent, 1024);
    float loudest = 0.05f;
    for (const float x : wave) loudest = std::max(loudest, std::fabs(x));
    drawCurve(s, graphFrame(s, graphSize(h)), {wave, -1.1f * loudest, 1.1f * loudest, s.theme.signal});

    std::vector<float> bars = spectrumDb(recent, sampleRate, 40, 30.f, 18000.f);
    for (float& b : bars) b = (b + 80.f) / 80.f;
    drawBars(s, graphFrame(s, graphSize(h), {}, -1.f), bars, s.theme.signal);

    const float db = linToDb(peak);
    const float textW = 4.6f * s.px;
    const ParamInfo& level = output.paramInfo(TrackOutput::PLevel);
    slider(s, valueOf(output, TrackOutput::PLevel), ImGui::GetContentRegionAvail().x - textW,
           "Level " + paramText(level, output.param(TrackOutput::PLevel)), std::max(0.f, (db + 60.f) / 66.f));
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    textAt(s.small, ImVec2(b.x, (a.y + b.y - s.small->FontSize) * 0.5f), textW, 1.f, packColor(s.theme.text), decibelText(db));
    endCard();
}

void drawArrows(const Style& s, ImVec2 o, const SoundLayout& l) {
    const auto at = [&](float x, float y) { return ImVec2(o.x + x, o.y + y); };
    const auto middle = [](const Box& b) { return b.y + b.h * 0.5f; };
    const auto across = [&](const Box& a, const Box& b, float fromY, float toY) {
        const float x = (a.right() + b.x) * 0.5f;
        const std::array<ImVec2, 4> path{at(a.right(), fromY), at(x, fromY), at(x, toY), at(b.x, toY)};
        arrow(s, path, false);
    };
    const float split = 0.5f * s.px;
    across(l.noise, l.mixer, middle(l.noise), middle(l.mixer) - split);
    across(l.oscillator, l.mixer, middle(l.oscillator), middle(l.mixer) + split);
    across(l.mixer, l.filterFrame, middle(l.mixer), middle(l.mixer));
    across(l.filterFrame, l.amp, middle(l.amp), middle(l.amp));
    across(l.amp, l.chain, middle(l.amp), middle(l.amp));
    const auto down = [&](float x, float from, float to, bool dashed) {
        const std::array<ImVec2, 2> path{at(x, from), at(x, to)};
        arrow(s, path, dashed);
    };
    down(l.chain.x + l.chain.w * 0.5f, l.chain.bottom(), l.output.y, false);
    down(l.lfo1.x + l.lfo1.w * 0.5f, l.lfo1.y, l.oscillator.bottom(), true);
    const float cutoffX = (std::max(l.filterFrame.x, l.lfo2.x) + std::min(l.filterFrame.right(), l.lfo2.right())) * 0.5f;
    down(cutoffX, l.lfo2.y, l.filterFrame.bottom(), true);
    down(l.amp.x + l.amp.w * 0.65f, l.envelope.y, l.amp.bottom(), true);
    // LFO 2 also moves the volume, so a second arrow goes around the filters to the amp.
    const float lane = l.lfo2.y - 1.1f * s.px, fromX = std::max(cutoffX + s.px, l.lfo2.right() - s.px);
    const std::array<ImVec2, 4> volume{at(fromX, l.lfo2.y), at(fromX, lane), at(l.amp.x + l.amp.w * 0.35f, lane),
                                       at(l.amp.x + l.amp.w * 0.35f, l.amp.bottom())};
    arrow(s, volume, true);
}

// --- Effect controls ---------------------------------------------------------------------------

void lineGraph(const Style& s, float height, const Points& y, float low, float high, bool on, float fillFrom = 2e9f,
               float horizontal = 0.5f) {
    const Box a = graphFrame(s, graphSize(height), {}, horizontal);
    drawCurve(s, a, {y, low, high, on ? s.theme.signal : s.theme.muted, on ? fillFrom : 2e9f});
}

void eqGraph(const Style& s, float height, EqFx& eq, float sampleRate) {
    const EqBands bands = designEq(eq.settings(), sampleRate);
    const Points y = sampled([&](float t) { return eqGainDb(bands, std::min(hzAt(t), sampleRate * 0.49f), sampleRate); });
    const Box a = graphFrame(s, graphSize(height), kDecades);
    drawCurve(s, a, {y, -15.f, 15.f, eq.on() ? s.theme.signal : s.theme.muted, eq.on() ? 0.f : 2e9f});
    constexpr int handles[3][2] = {{EqFx::PLoF, EqFx::PLoG}, {EqFx::PMidF, EqFx::PMidG}, {EqFx::PHiF, EqFx::PHiG}};
    constexpr const char* labels[3] = {"1", "2", "3"};
    for (int i = 0; i < 3; ++i) {
        const int freq = handles[i][0], gain = handles[i][1];
        ImVec2 at(logUnlerp(20.f, 20000.f, eq.param(freq)), (eq.param(gain) + 15.f) / 30.f);
        if (dragHandle(s, labels[i], a, &at, labels[i], eq.on())) {
            eq.setParam(freq, hzAt(at.x));
            eq.setParam(gain, at.y * 30.f - 15.f);
        }
        hint("Drag sideways for the frequency, up and down for the gain.");
    }
}

void effectGraph(const Style& s, int kind, float height, Track& v, float sampleRate, float bpm) {
    switch (kind) {
        case 0: {
            DistortionFx& d = v.dist();
            const int mode = d.choice(DistortionFx::PMode);
            const float drive = d.param(DistortionFx::PDrive);
            const Points y = sampled([&](float t) { return distort(2.f * t - 1.f, mode, drive); });
            const float top = 1.15f * std::max(std::fabs(y.front()), std::fabs(y.back()));
            lineGraph(s, height, y, -top, top, d.on());
            break;
        }
        case 1: {
            BitcrusherFx& c = v.crush();
            // Show at most 48 held samples per picture, so the steps stay visible at high rates.
            const float steps = lerp(10.f, 48.f, logUnlerp(500.f, 48000.f, c.param(BitcrusherFx::PRate)));
            lineGraph(s, height, sampled([&](float t) {
                          return crushBits(std::sin(kTwoPi * std::floor(t * steps) / steps), c.param(BitcrusherFx::PBits));
                      }), -1.15f, 1.15f, c.on());
            break;
        }
        case 2: {
            CompressorFx& c = v.comp();
            lineGraph(s, height, sampled([&](float t) {
                          const float in = -60.f + 60.f * t;
                          return in + c.param(CompressorFx::PMakeup) +
                                 compressorGainDb(in, c.param(CompressorFx::PThresh), c.param(CompressorFx::PRatio),
                                                  c.param(CompressorFx::PKnee));
                      }), -60.f, 6.f, c.on(), -60.f, 6.f / 66.f);
            break;
        }
        case 3: eqGraph(s, height, v.eq(), sampleRate); break;
        case 4:
        case 5:
        case 6: {
            // The sweep of the left and right side over four seconds.
            const Effect& fx = *v.effects()[static_cast<std::size_t>(kind)];
            const bool phaser = kind == 6;
            const float rate = fx.param(phaser ? static_cast<int>(PhaserFx::PRate) : static_cast<int>(ChorusFx::PRate));
            const float depth = fx.param(phaser ? static_cast<int>(PhaserFx::PDepth) : static_cast<int>(ChorusFx::PDepth));
            const Box a = graphFrame(s, graphSize(height));
            for (const float side : {0.25f, 0.f}) {
                const Points y = sampled([&](float t) { return depth * std::sin(kTwoPi * (4.f * rate * t + side)); });
                const ImVec4 on = side > 0.f ? s.theme.modulation : s.theme.signal;
                drawCurve(s, a, {y, -1.1f, 1.1f, fx.on() ? on : s.theme.muted});
            }
            break;
        }
        case 7: {
            TremoloFx& t = v.tremolo();
            const int shape = t.choice(TremoloFx::PShape);
            lineGraph(s, height, sampled([&](float x) {
                          return tremoloGain(shape, wrap01(x * 4.f), t.param(TremoloFx::PDepth));
                      }), 0.f, 1.1f, t.on(), 0.f, -1.f);
            break;
        }
        case 8: {
            // Echoes over two seconds: the first bar is the note itself.
            DelayFx& d = v.delay();
            const float time = delaySeconds(d.choice(DelayFx::PSync), d.param(DelayFx::PTime), bpm);
            std::vector<float> bars(64, 0.f);
            bars[0] = 1.f;
            float level = d.param(DelayFx::PMix);
            for (float at = time; at < 2.f && level > 0.005f; at += std::max(time, 0.02f), level *= d.param(DelayFx::PFb)) {
                float& bar = bars[static_cast<std::size_t>(at * 31.99f)];
                bar = std::max(bar, level);
            }
            drawBars(s, graphFrame(s, graphSize(height), {}, -1.f), bars, d.on() ? s.theme.signal : s.theme.muted);
            break;
        }
        default: {
            ReverbFx& r = v.reverb();
            const float pre = r.param(ReverbFx::PPredelay), decay = r.param(ReverbFx::PDecay);
            lineGraph(s, height, sampled([&](float t) {
                          const float at = t * 4.f - pre;
                          return at < 0.f ? 0.f : std::exp(-6.9f * at / decay);
                      }), 0.f, 1.1f, r.on(), 0.f, -1.f);
        }
    }
}

void effectControls(const Style& s, int kind, Track& v, float bpm) {
    const auto row = [&](std::initializer_list<int> list) { knobs(s, *v.effects()[static_cast<std::size_t>(kind)], list); };
    const auto time = [&](Effect& fx, int knobIndex, int syncIndex, const std::string& synced) {
        if (fx.choice(syncIndex) == 0) knob(s, fx, knobIndex);
        else knob(s, valueOf(fx, knobIndex), synced);
        ImGui::SameLine(0, 0);
    };
    switch (kind) {
        case 0: row({DistortionFx::PDrive, DistortionFx::PTone, DistortionFx::PMix}); break;
        case 1: row({BitcrusherFx::PRate, BitcrusherFx::PBits, BitcrusherFx::PMix}); break;
        case 2:
            row({CompressorFx::PThresh, CompressorFx::PRatio, CompressorFx::PAttack, CompressorFx::PRelease,
                 CompressorFx::PKnee, CompressorFx::PMakeup});
            break;
        case 3: row({EqFx::PLoF, EqFx::PLoG, EqFx::PMidF, EqFx::PMidG, EqFx::PMidQ, EqFx::PHiF, EqFx::PHiG}); break;
        case 4: row({ChorusFx::PRate, ChorusFx::PDepth, ChorusFx::PMix}); break;
        case 5: row({FlangerFx::PRate, FlangerFx::PDepth, FlangerFx::PFb, FlangerFx::PMix}); break;
        case 6: row({PhaserFx::PRate, PhaserFx::PDepth, PhaserFx::PFb, PhaserFx::PMix}); break;
        case 7: {
            TremoloFx& t = v.tremolo();
            time(t, TremoloFx::PRate, TremoloFx::PSync, kSyncNames[t.choice(TremoloFx::PSync)]);
            row({TremoloFx::PDepth});
            break;
        }
        case 8: {
            DelayFx& d = v.delay();
            const ParamInfo& p = d.paramInfo(DelayFx::PTime);
            time(d, DelayFx::PTime, DelayFx::PSync, paramText(p, delaySeconds(d.choice(DelayFx::PSync), 0.f, bpm)));
            row({DelayFx::PFb, DelayFx::PTone, DelayFx::PMix});
            break;
        }
        default:
            row({ReverbFx::PSize, ReverbFx::PDecay, ReverbFx::PDamp, ReverbFx::PPredelay, ReverbFx::PMix});
    }
}

/// The buttons between an effect's title and its graph.
void effectModes(const Style& s, int kind, Track& v) {
    if (kind == 0) choices(s, v.dist(), DistortionFx::PMode);
    if (kind == 6) choices(s, v.phaser(), PhaserFx::PStages);
    if (kind == 7) {
        choices(s, v.tremolo(), TremoloFx::PShape);
        flow(7.f * s.px);
        choiceMenu(s, "Sync", v.tremolo(), TremoloFx::PSync, 4.6f);
    }
    if (kind == 8) {
        choices(s, v.delay(), DelayFx::PPing);
        flow(7.f * s.px);
        choiceMenu(s, "Sync", v.delay(), DelayFx::PSync, 4.6f);
    }
    if (kind == 9) choices(s, v.reverb(), ReverbFx::PType);
}

struct EffectShape {
    float width;  // minimum, in ems
    int knobs;
    bool modes;
};
constexpr std::array<EffectShape, kFxCount> kEffectShapes{{{18.5f, 3, true},
                                                           {18.f, 3, false},
                                                           {29.f, 6, false},
                                                           {33.5f, 7, false},
                                                           {18.f, 3, false},
                                                           {20.f, 4, false},
                                                           {20.f, 4, true},
                                                           {20.f, 2, true},
                                                           {23.f, 4, true},
                                                           {24.5f, 5, true}}};

}  // namespace

void drawNotes(const Style& s, PanelState& state, AudioEngine& engine, Track& v, int track) {
    const NotesLayout l = notesLayout(ImGui::GetContentRegionAvail().x, s.px, v.seq().length(), shownRows(v));
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    arpeggiatorCard(s, origin, l.arpeggiator, v.arp());
    sequencerCard(s, state, origin, l.sequencer, l.stepColumns, v, engine, track);
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(1, l.height));
}

namespace {

void micArrows(const Style& s, ImVec2 o, const SoundLayout& l) {
    const auto at = [&](float x, float y) { return ImVec2(o.x + x, o.y + y); };
    const auto line = [&](ImVec2 a, ImVec2 b, bool dashed) {
        const std::array<ImVec2, 2> path{a, b};
        arrow(s, path, dashed);
    };
    const float y = l.amp.y + l.amp.h * 0.5f, takeX = l.noise.w * 0.5f;
    line(at(l.noise.right(), y), at(l.filterFrame.x, y), false);
    line(at(l.filterFrame.right(), y), at(l.amp.x, y), false);
    line(at(l.amp.right(), y), at(l.chain.x, y), false);
    line(at(l.chain.x + l.chain.w * 0.5f, l.chain.bottom()), at(l.chain.x + l.chain.w * 0.5f, l.output.y), false);
    line(at(takeX, l.oscillator.y), at(takeX, l.noise.bottom()), false);
    line(at(l.filterFrame.x + l.filterFrame.w * 0.5f, l.lfo2.y), at(l.filterFrame.x + l.filterFrame.w * 0.5f, l.filterFrame.bottom()), true);
    line(at(l.amp.x + l.amp.w * 0.5f, l.lfo2.y), at(l.amp.x + l.amp.w * 0.5f, l.amp.bottom()), true);
}

/// The signal flow of a mic track, from the microphone to the track's output.
void drawMicSound(const Style& s, PanelState& state, AudioEngine& engine, Track& v) {
    const SoundLayout l = micLayout(ImGui::GetContentRegionAvail().x, s.px);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    if (l.diagram) micArrows(s, o, l);
    beginCard(s, "microphone", o, l.noise, CardKind::Source, "Microphone");
    explainWindow(s, "mic");
    const float hearW = buttonWidth("Hear me");
    titleRight(hearW);
    hearButton(s, v.mic(), "voice" + std::to_string(engine.tracks().selectedIndex() + 1) + ".mic.hear", ImVec2(hearW, 0));
    const float column = 6.5f * s.px;
    micSettings(s, state, engine, column, std::max(6.f * s.px, std::min(17.f * s.px, ImGui::GetContentRegionAvail().x - column)));
    if (ImGui::GetContentRegionAvail().y > 7.f * s.px) {
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, s.theme.muted);
        ImGui::TextWrapped("To record, choose the number of bars on the track above, press Rec and sing. It stops by itself after one round.\n\n"
                           "Wear headphones, or the microphone hears the music too.");
        ImGui::PopStyleColor();
    }
    endCard();
    beginCard(s, "take", o, l.oscillator, CardKind::Source, ("Take " + std::string(loopName(v.looper().slot()))).c_str(), v.loopFilled(v.looper().slot()));
    explainWindow(s, "mic.take");
    takePicture(s, engine, v, trackColor(s, engine, engine.tracks().selectedIndex()), ImGui::GetContentRegionAvail());
    endCard();
    filterGroup(s, o, l, v.filters(), 1);
    beginCard(s, "amp", o, l.amp, CardKind::Level, "Amp");
    explainWindow(s, "amp");
    knobs(s, v.amp(), {Amp::PGain});
    endCard();
    chainCard(s, state, o, l.chain, v);
    outputCard(s, state, o, l.output, engine.sampleRate(), v.peak(), v.output());
    lfoCard(s, "lfo2", o, l.lfo2, v.lfo2(), "LFO 2: cutoff, volume", true);
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(1, l.height));
}

}  // namespace

void drawSound(const Style& s, PanelState& state, AudioEngine& engine, Track& v) {
    if (v.mic().on()) return drawMicSound(s, state, engine, v);
    const SoundLayout l = soundLayout(ImGui::GetContentRegionAvail().x, s.px);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    if (l.diagram) drawArrows(s, o, l);
    const int copies = v.noteCount();
    noiseCard(s, o, l.noise, v.noise(), copies);
    oscillatorCard(s, o, l.oscillator, v.osc(), copies);
    beginCard(s, "mixer", o, l.mixer, CardKind::Level, "Mixer", true, copies);
    explainWindow(s, "mix");
    knobs(s, v.mix(), {Mixer::POsc, Mixer::PNoise});
    endCard();
    filterGroup(s, o, l, v.filters(), copies);
    beginCard(s, "amp", o, l.amp, CardKind::Level, "Amp", true, copies);
    explainWindow(s, "amp");
    knobs(s, v.amp(), {Amp::PGain, Amp::PVelSens});
    endCard();
    chainCard(s, state, o, l.chain, v);
    outputCard(s, state, o, l.output, engine.sampleRate(), v.peak(), v.output());
    lfoCard(s, "lfo1", o, l.lfo1, v.lfo1(), "LFO 1: pitch", false);
    lfoCard(s, "lfo2", o, l.lfo2, v.lfo2(), "LFO 2: cutoff, volume", true);
    envelopeCard(s, o, l.envelope, v.env(), v.notes());
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(1, l.height));
}

void drawEffects(const Style& s, PanelState& state, AudioEngine& engine, Track& v) {
    const float width = ImGui::GetContentRegionAvail().x;
    std::vector<Cell> cells;
    for (const EffectShape& e : kEffectShapes) {
        const float w = std::min(e.width, width / s.px);
        cells.push_back({w, cardHeight(e.modes ? 1 : 0, 3.4f, knobRows(e.knobs, w))});
    }
    const std::vector<Box> boxes = flowCards(cells, width, s.px);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const auto effects = v.effects();
    for (int i = 0; i < kFxCount; ++i) {
        const Box& b = boxes[static_cast<std::size_t>(i)];
        Effect& fx = *effects[static_cast<std::size_t>(i)];
        ImGui::PushID(i);
        beginCard(s, "fx", o, b, CardKind::Effect, kEffectRows[static_cast<std::size_t>(i)].title, fx.on());
        explainWindow(s, kEffectRows[static_cast<std::size_t>(i)].topic);
        powerSwitch(s, fx);
        effectModes(s, i, v);
        const int rows = knobRows(kEffectShapes[static_cast<std::size_t>(i)].knobs, b.w / s.px);
        effectGraph(s, i, remainingHeight(s, rows, em::kKnobH), v, engine.sampleRate(), engine.clock().bpm());
        effectControls(s, i, v, engine.clock().bpm());
        endCard();
        if (state.scrollToEffect == i) {
            ImGui::SetScrollHereY(0.5f);
            state.scrollToEffect = -1;
        }
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(1, bottomOf(boxes)));
}

}  // namespace synth::ui
