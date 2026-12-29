// SPDX-License-Identifier: GPL-3.0-or-later
#include "gui/sound_editor.h"

#include "edit/take_edit.h"
#include "gui/keys.h"
#include "imgui_internal.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <utility>

namespace synth::ui {
namespace {
using Editor = PanelState::SoundEditor;
using Session = Editor::Session;

constexpr float kStep = 1.2589254f;    // 2 dB, for Louder and Quieter
constexpr double kNudge = 0.01;        // seconds, for Earlier and Later

/// What is being edited now, whichever of the two kinds it is.
struct Subject {
    Track* track = nullptr;     // of a take
    Recorder* tape = nullptr;   // of the mix
    double rate = 48000.0;
    int channels = 1;
    double beat = 0.0;          // samples in a quarter note of a take
    ReadOriginal read;
    PeakOfOriginal peak;
    int version = 0;            // changes when `peak` may say something else
};

/// Find the take, and begin anew if it is not the one that was edited here before.
std::optional<Subject> takeSubject(Session& session, AudioEngine& engine, int number, int slot) {
    Track& track = engine.tracks().track(number);
    const TakePtr take = track.mic().on() && number < engine.tracks().trackCount() ? track.mic().takes().get(slot) : nullptr;
    if (!take || take->open()) return std::nullopt;
    if (take != session.shown) {
        session = Session{};
        session.original = session.shown = take;
        session.history = newHistory(take->frames());
    }
    Subject it;
    it.track = &track;
    it.rate = static_cast<double>(take->rate());
    it.beat = it.rate * 60.0 / static_cast<double>(take->bpm());
    it.read = [original = session.original](int64_t at, std::span<float> out) {
        for (std::size_t i = 0; i < out.size(); ++i) out[i] = original->at(static_cast<int>(at) + static_cast<int>(i));
    };
    it.peak = [original = session.original](int64_t from, int64_t to) {
        const double all = static_cast<double>(original->frames());
        return original->peak(static_cast<double>(from) / all, static_cast<double>(to) / all);
    };
    return it;
}

std::optional<Subject> mixSubject(Session& session, AudioEngine& engine) {
    Recorder* const tape = engine.recorder();
    if (!tape || tape->recordingMix() || tape->chosen().empty()) return std::nullopt;
    const std::filesystem::path path = tape->chosen();
    const Sound edits = tape->edits();
    if (edits.original <= 0) return std::nullopt;
    if (path != session.path || !(edits == session.history.sound())) {
        auto reader = WavReader::open(path);
        if (!reader) return std::nullopt;
        session = Session{};
        session.path = path;
        session.history = withVersion(newHistory(edits.original), edits);
        session.file = std::make_shared<WavReader>(std::move(*reader));
    }
    Subject it;
    it.tape = tape;
    it.rate = static_cast<double>(tape->originalRate());
    it.channels = 2;
    it.read = [file = session.file](int64_t at, std::span<float> out) {
        file->seek(static_cast<uint64_t>(at));
        const std::size_t got = file->read(out);
        std::fill(out.begin() + static_cast<std::ptrdiff_t>(2 * got), out.end(), 0.f);
    };
    it.peak = [tape](int64_t from, int64_t to) { return tape->originalPeak(from, to); };
    it.version = tape->peakVersion();
    return it;
}

bool loopPlays(const Editor& ed, const Subject& it, AudioEngine& engine) {
    const Looper& loop = it.track->looper();
    return loop.on() && engine.clock().playing() && loop.slot() == ed.slot && !engine.song().on();
}

/// Let the sound be heard as the history says now.
void publish(Editor& ed, Session& session, const Subject& it) {
    const Sound& sound = session.history.sound();
    ++session.revision;
    if (it.tape) return it.tape->edit(session.path, sound);
    // A take never changes, because files are named after it. So each version is a new one.
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    session.shown = untouched(sound) ? session.original
                                     : editedTake(*session.original, sound, recordingName(now, "take-edited") + "-" + std::to_string(ed.track + 1) +
                                                                                loopName(ed.slot) + std::to_string(++ed.made));
    it.track->mic().takes().swapIn(ed.slot, session.shown);
}

void apply(Editor& ed, Session& session, const Subject& it, Sound sound) {
    // A take stays as long as its loop.
    if (it.track) sound = withLength(sound, session.history.sound().original);
    if (soundFrames(sound) == 0) return;
    EditHistory next = withVersion(session.history, std::move(sound));
    if (next.now == session.history.now) return;
    session.history = std::move(next);
    publish(ed, session, it);
}

void step(Editor& ed, Session& session, const Subject& it, bool back) {
    if (back ? !session.history.canUndo() : !session.history.canRedo()) return;
    session.history = back ? undone(session.history) : redone(session.history);
    publish(ed, session, it);
}

/// Keep the view and the selection inside a sound of this length.
void fit(Session& v, int64_t all, float columns) {
    const double length = static_cast<double>(all), least = std::min(length, std::max(32.0, 0.5 * static_cast<double>(columns)));
    double span = v.to > v.from ? std::clamp(v.to - v.from, least, length) : length;
    if (v.whole) span = length;
    v.from = std::clamp(v.from, 0.0, length - span);
    v.to = v.from + span;
    v.whole = span >= length;
    v.mark = std::clamp<int64_t>(v.mark, 0, all);
    v.selection.from = std::clamp<int64_t>(v.selection.from, 0, all);
    v.selection.to = std::clamp(v.selection.to, v.selection.from, all);
}

/// Make the visible part larger or smaller around one place in it.
void zoom(Session& v, double center, double factor) {
    v.from = center - (center - v.from) * factor;
    v.to = center + (v.to - center) * factor;
    v.whole = false;
}

/// How loud each column of the picture is. Worked out again only when something changed.
const std::vector<float>& levels(Session& v, const Subject& it, int columns) {
    const Session::Drawn key{v.revision, it.version, columns, v.from, v.to, {}};
    if (v.drawn.sameAs(key)) return v.drawn.levels;
    v.drawn = key;
    v.drawn.levels.assign(static_cast<std::size_t>(columns), 0.f);
    const Sound& sound = v.history.sound();
    const double each = (v.to - v.from) / columns;
    const auto placeOf = [&](int column) { return static_cast<int64_t>(v.from + each * column); };
    if (each >= 2048.0) {
        for (int x = 0; x < columns; ++x) v.drawn.levels[static_cast<std::size_t>(x)] = soundPeak(sound, {placeOf(x), std::max(placeOf(x) + 1, placeOf(x + 1))}, it.peak);
        return v.drawn.levels;
    }
    // From near, the stored levels are too coarse, so look at the sound itself.
    const int64_t first = placeOf(0);
    const std::size_t width = static_cast<std::size_t>(it.channels);
    std::vector<float> part(static_cast<std::size_t>(placeOf(columns) - first + 2) * width);
    renderSound(sound, first, part, it.channels, it.rate, it.read);
    for (int x = 0; x < columns; ++x) {
        const std::size_t a = static_cast<std::size_t>(placeOf(x) - first) * width, b = std::max(a + width, static_cast<std::size_t>(placeOf(x + 1) - first) * width);
        for (std::size_t i = a; i < std::min(b, part.size()); ++i) v.drawn.levels[static_cast<std::size_t>(x)] = std::max(v.drawn.levels[static_cast<std::size_t>(x)], std::fabs(part[i]));
    }
    return v.drawn.levels;
}

/// Play the loop with the take, or the recording: the chosen part, or from the line on.
void togglePlay(const Editor& ed, const Session& v, const Subject& it, AudioEngine& engine) {
    if (it.track) {
        const bool playing = loopPlays(ed, it, engine);
        if (!playing) it.track->looper().select(ed.slot);
        return engine.loop(ed.track, !playing);
    }
    if (it.tape->playing() || v.selection.frames() == 0) return engine.playRecording(!it.tape->playing());
    engine.playRecording(static_cast<double>(v.selection.from) / it.rate, static_cast<double>(v.selection.to) / it.rate);
}

std::string timeText(double seconds) {
    const int64_t ms = std::llround(std::max(0.0, seconds) * 1000.0);
    char text[32];
    std::snprintf(text, sizeof text, "%d:%02d.%03d", static_cast<int>(ms / 60000), static_cast<int>(ms / 1000 % 60), static_cast<int>(ms % 1000));
    return text;
}

/// Distance between two lines of the picture, in samples: beats and bars for a take, seconds for the mix.
double gridStep(const Session& v, const Subject& it, float width, float least) {
    const double perPixel = (v.to - v.from) / static_cast<double>(width), need = perPixel * static_cast<double>(least);
    if (it.beat > 0.0) {
        for (const double beats : {0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0, 64.0})
            if (beats * it.beat >= need) return beats * it.beat;
        return 256.0 * it.beat;
    }
    for (const double seconds : {0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 30.0, 60.0, 300.0})
        if (seconds * it.rate >= need) return seconds * it.rate;
    return 1800.0 * it.rate;
}

void drawGrid(const Style& s, const Session& v, const Subject& it, ImVec2 p, ImVec2 q) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float width = q.x - p.x;
    const double step = gridStep(v, it, width, 4.5f * s.px);
    for (double at = std::ceil(v.from / step) * step; at < v.to; at += step) {
        const float x = p.x + width * static_cast<float>((at - v.from) / (v.to - v.from));
        dl->AddLine(ImVec2(x, p.y), ImVec2(x, q.y), packColor(s.theme.graphGrid), std::max(1.f, 0.05f * s.px));
        char text[32];
        if (it.beat > 0.0) {
            const int quarters = static_cast<int>(std::llround(at / it.beat * 4.0));
            if (quarters % 16 == 0) std::snprintf(text, sizeof text, "%d", quarters / 16 + 1);
            else if (quarters % 4 == 0) std::snprintf(text, sizeof text, "%d.%d", quarters / 16 + 1, quarters / 4 % 4 + 1);
            else std::snprintf(text, sizeof text, "%d.%d.%d", quarters / 16 + 1, quarters / 4 % 4 + 1, quarters % 4 + 1);
        } else if (step >= it.rate) {
            const int seconds = static_cast<int>(std::llround(at / it.rate));
            std::snprintf(text, sizeof text, "%d:%02d", seconds / 60, seconds % 60);
        } else {
            std::snprintf(text, sizeof text, "%.2f s", at / it.rate);
        }
        textAt(s.small, ImVec2(x + 0.2f * s.px, p.y + 0.1f * s.px), 4.f * s.px, 0.f, packColor(s.theme.muted), text);
    }
}

/// Where the sound is played now, in samples, or a negative number.
double playPlace(const Session& v, const Subject& it, AudioEngine& engine, int slot) {
    if (it.tape) return it.tape->playing() ? it.tape->position() * it.rate : -1.0;
    const Looper& loop = it.track->looper();
    if (loop.slot() != slot || loop.position() < 0.f) return -1.0;
    const double at = static_cast<double>(loop.position()) * loop.beats() * 60.0 / static_cast<double>(engine.clock().bpm()) * it.rate;
    return at < static_cast<double>(v.history.sound().original) ? at : -1.0;
}

/// Move a place to the nearest line, if the user wants that.
int64_t snapped(const Editor& ed, const Session& v, const Subject& it, double at, float width, float px) {
    if (ed.snap && it.beat > 0.0) {
        const double step = std::min(it.beat, gridStep(v, it, width, 0.8f * px));
        at = std::round(at / step) * step;
    }
    return std::clamp<int64_t>(std::llround(at), 0, soundFrames(v.history.sound()));
}

/// Choose a part with the mouse, or a place with a click. The wheel zooms.
void usePicture(const Style& s, Editor& ed, Session& v, const Subject& it, ImVec2 p, float width) {
    const ImGuiIO& io = ImGui::GetIO();
    const double perPixel = (v.to - v.from) / static_cast<double>(width);
    const double mouse = v.from + static_cast<double>(io.MousePos.x - p.x) * perPixel;
    const auto near = [&](int64_t place) { return std::fabs(static_cast<double>(place) - mouse) < static_cast<double>(0.45f * s.px) * perPixel; };
    const bool chosen = v.selection.frames() > 0;
    if (ImGui::IsItemHovered()) {
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelX);
        if (chosen && (near(v.selection.from) || near(v.selection.to))) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        const float sideways = io.MouseWheelH - (io.KeyShift ? io.MouseWheel : 0.f);
        if (sideways != 0.f) {
            const double by = 0.1 * static_cast<double>(sideways) * (v.to - v.from);
            v.from += by;
            v.to += by;
        } else if (io.MouseWheel != 0.f) {
            zoom(v, mouse, std::pow(0.8, static_cast<double>(io.MouseWheel)));
        }
    }
    const int64_t here = snapped(ed, v, it, mouse, width, s.px);
    if (ImGui::IsItemActivated()) {
        // Taking hold of one end keeps the other one where it is.
        v.anchor = chosen && near(v.selection.from) ? v.selection.to : chosen && near(v.selection.to) ? v.selection.from : io.KeyShift ? v.mark : here;
        v.pressedAt = io.MousePos.x;
        v.moved = v.anchor != here;
    }
    if (ImGui::IsItemActive()) {
        v.moved = v.moved || std::fabs(io.MousePos.x - v.pressedAt) > 0.25f * s.px;
        v.selection = v.moved ? SoundRange{std::min(v.anchor, here), std::max(v.anchor, here)} : SoundRange{here, here};
        v.mark = v.selection.from;
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        v.selection = {0, soundFrames(v.history.sound())};
        v.moved = false;
        v.keepAll = true;
    }
    if (v.keepAll) {  // the second click of the two is still held
        v.selection = {0, soundFrames(v.history.sound())};
        v.mark = 0;
        v.keepAll = ImGui::IsItemActive();
    }
    if (ImGui::IsItemDeactivated() && it.tape && v.selection.frames() == 0 && soundFrames(v.history.sound()) > 0)
        it.tape->seek(static_cast<double>(v.mark) / static_cast<double>(soundFrames(v.history.sound())));
}

void picture(const Style& s, Editor& ed, Session& v, const Subject& it, AudioEngine& engine, ImVec2 size) {
    const Theme& t = s.theme;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + size.x, p.y + size.y);
    ImGui::InvisibleButton("sound", size);
    usePicture(s, ed, v, it, p, size.x);
    fit(v, soundFrames(v.history.sound()), size.x);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(p, q, true);
    dl->AddRectFilled(p, q, packColor(t.graph), 0.25f * s.px);
    drawGrid(s, v, it, p, q);
    const auto xOf = [&](double place) { return p.x + size.x * static_cast<float>((place - v.from) / (v.to - v.from)); };
    const float a = xOf(static_cast<double>(v.selection.from)), b = xOf(static_cast<double>(v.selection.to));
    const bool chosen = v.selection.frames() > 0;
    if (chosen) dl->AddRectFilled(ImVec2(a, p.y), ImVec2(b, q.y), packColor(t.accent, 0.22f));
    const float middle = 0.5f * (p.y + q.y + s.small->FontSize), half = 0.5f * (q.y - p.y - s.small->FontSize) - 0.2f * s.px;
    const std::vector<float>& loud = levels(v, it, static_cast<int>(size.x));
    const ImU32 ink = packColor(t.signal, 0.9f), hot = packColor(t.record);
    for (std::size_t i = 0; i < loud.size(); ++i) {
        const float x = p.x + static_cast<float>(i), h = std::max(0.5f, half * std::sqrt(std::min(1.f, loud[i])));  // the root keeps quiet passages visible
        dl->AddRectFilled(ImVec2(x, middle - h), ImVec2(x + 1.f, middle + h), loud[i] > 1.f ? hot : ink);
    }
    const float thick = std::max(1.5f, 0.1f * s.px);
    if (chosen)
        for (const float x : {a, b}) dl->AddLine(ImVec2(x, p.y), ImVec2(x, q.y), packColor(t.accent), thick);
    else dl->AddLine(ImVec2(a, p.y), ImVec2(a, q.y), packColor(t.text, 0.8f), thick);
    if (const double at = playPlace(v, it, engine, ed.slot); at >= 0.0) dl->AddLine(ImVec2(xOf(at), p.y), ImVec2(xOf(at), q.y), packColor(t.modulation), thick);
    dl->PopClipRect();
}

/// The whole sound as a thin bar, with the part that the picture shows. Drag it to look elsewhere.
void scroller(const Style& s, Session& v, float width) {
    const ImVec2 p = ImGui::GetCursorScreenPos(), size(width, 0.7f * s.px);
    const double all = static_cast<double>(soundFrames(v.history.sound()));
    ImGui::InvisibleButton("scroller", size);
    if (ImGui::IsItemActive()) {
        const double center = static_cast<double>((ImGui::GetIO().MousePos.x - p.x) / width) * all, half = 0.5 * (v.to - v.from);
        v.from = std::clamp(center - half, 0.0, std::max(0.0, all - 2 * half));
        v.to = v.from + 2 * half;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float round = 0.3f * s.px;
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), packColor(s.theme.graph), round);
    const float a = p.x + width * static_cast<float>(v.from / all), b = p.x + width * static_cast<float>(v.to / all);
    dl->AddRectFilled(ImVec2(a, p.y), ImVec2(std::max(b, a + 0.5f * s.px), p.y + size.y), packColor(ImGui::IsItemHovered() || ImGui::IsItemActive() ? s.theme.muted : s.theme.controlHover), round);
}

/// The buttons that change the sound. Each works on the chosen part, or says what it needs.
class Tools {
public:
    Tools(const Style& s, Editor& ed, Session& v, const Subject& it) : s_(s), ed_(ed), v_(v), it_(it) {}

    void draw() {
        const Sound& now = v_.history.sound();
        const SoundRange part = v_.selection, all{0, soundFrames(now)};
        const bool chosen = part.frames() > 0;
        const SoundRange target = chosen ? part : all;
        const char* const need = "\n\nFirst choose a part: drag across the picture.";
        const auto needs = [&](const std::string& what) { return chosen ? what : what + need; };

        if (tool("Keep", chosen, needs(it_.track ? "Keep only this. Everything else becomes silent. What you keep stays in its place in the loop." : "Keep only this. Everything else is cut away."))) keepOnly();
        if (tool("Cut", chosen && part.frames() < all.frames(), needs(it_.track ? "Take this part out. What follows moves up, and the end is filled with silence." : "Take this part out. What follows moves up.") + "\n(Delete)")) cutOut();
        if (tool("Silence", chosen, needs("Make this part silent. Everything stays in its place."))) apply(ed_, v_, it_, withSilence(now, part));
        if (tool("Copy", chosen, needs("Remember this part, to put it somewhere else with Paste.") + "\n(" SYNTH_CTRL "+C)")) copy();
        if (tool("Paste", canPaste(), "Put the copied part where you clicked. It replaces what is there." + std::string(canPaste() ? "" : "\n\nFirst copy a part.") + "\n(" SYNTH_CTRL "+V)")) paste();
        gap();
        const std::string whole = chosen ? "" : "\n\nNothing is chosen, so it is about the whole recording.";
        if (tool("Quieter", true, "2 dB quieter. Click again for more." + whole)) apply(ed_, v_, it_, withGain(now, target, 1.f / kStep));
        if (tool("Louder", true, "2 dB louder. Click again for more. Red places are too loud." + whole)) apply(ed_, v_, it_, withGain(now, target, kStep));
        if (tool("Loudest", true, "As loud as it can be without distortion." + whole)) normalize(target);
        gap();
        const SoundRange in = chosen ? part : SoundRange{0, v_.mark}, out = chosen ? part : SoundRange{v_.mark, all.to};
        if (tool("Fade in", in.frames() > 0, chosen ? "Let this part come in slowly." : "From the beginning to the line, let it come in slowly.\n\nClick where the fade should end, or choose a part.")) apply(ed_, v_, it_, withFade(now, in, true));
        if (tool("Fade out", out.frames() > 0, chosen ? "Let this part go away slowly." : "From the line to the end, let it go away slowly.\n\nClick where the fade should begin, or choose a part.")) apply(ed_, v_, it_, withFade(now, out, false));
        if (tool("Reverse", true, "Play it backwards." + whole)) apply(ed_, v_, it_, withReversed(now, target));
        if (it_.track) timing();
    }

    void keys() {
        const ImGuiIO& io = ImGui::GetIO();
        if (io.WantTextInput) return;
        const bool chosen = v_.selection.frames() > 0;
        if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false)) cutOut();
        if (!io.KeyCtrl) return;
        if (ImGui::IsKeyPressed(ImGuiKey_Z)) step(ed_, v_, it_, !io.KeyShift);
        if (ImGui::IsKeyPressed(ImGuiKey_Y)) step(ed_, v_, it_, false);
        if (ImGui::IsKeyPressed(ImGuiKey_C, false) && chosen) copy();
        if (ImGui::IsKeyPressed(ImGuiKey_X, false) && chosen) {
            copy();
            cutOut();
        }
        if (ImGui::IsKeyPressed(ImGuiKey_V, false) && canPaste()) paste();
        if (ImGui::IsKeyPressed(ImGuiKey_A, false)) v_.selection = {0, soundFrames(v_.history.sound())};
    }

private:
    /// Go on in the same row if there is room.
    void next(const char* label) {
        if (!first_) flow(toolWidth(s_, label), gap_ ? 1.1f * s_.px : 0.25f * s_.px);
        first_ = gap_ = false;
    }
    void gap() { gap_ = true; }
    bool tool(const char* label, bool can, const std::string& what) {
        next(label);
        ImGui::BeginDisabled(!can);
        const bool clicked = toolButton(s_, label);
        ImGui::EndDisabled();
        hint(what);
        explain(s_, "edit.tools");
        return clicked;
    }
    void clearSelection(int64_t mark) {
        v_.selection = {mark, mark};
        v_.mark = mark;
    }
    void keepOnly() {
        const SoundRange part = v_.selection;
        apply(ed_, v_, it_, it_.track ? withOnly(v_.history.sound(), part) : partOf(v_.history.sound(), part));
        if (it_.track) return;
        clearSelection(0);
        v_.whole = true;
    }
    void cutOut() {
        const SoundRange part = v_.selection;
        if (part.frames() == 0 || part.frames() >= soundFrames(v_.history.sound())) return;
        apply(ed_, v_, it_, withoutPart(v_.history.sound(), part));
        clearSelection(part.from);
    }
    void copy() { v_.copied = partOf(v_.history.sound(), v_.selection); }
    bool canPaste() const { return !v_.copied.pieces.empty(); }
    void paste() {
        const int64_t at = v_.mark, end = at + soundFrames(v_.copied);
        apply(ed_, v_, it_, withPasted(v_.history.sound(), at, v_.copied));
        v_.selection = {at, std::min(end, soundFrames(v_.history.sound()))};
    }
    void normalize(SoundRange part) {
        constexpr float kLoudest = 0.891f;  // 1 dB below the limit
        const float peak = soundPeak(v_.history.sound(), part, it_.peak);
        if (peak > 1.0e-5f) apply(ed_, v_, it_, withGain(v_.history.sound(), part, kLoudest / peak));
    }
    /// Only for takes: they have a loop to be in time with.
    void timing() {
        gap();
        const int64_t by = std::llround(kNudge * it_.rate);
        if (tool("Earlier", true, "Move the whole take 10 ms earlier. Good for a voice that is a little late.")) apply(ed_, v_, it_, shifted(v_.history.sound(), -by));
        if (tool("Later", true, "Move the whole take 10 ms later.")) apply(ed_, v_, it_, shifted(v_.history.sound(), by));
        next("Snap");
        if (toolButton(s_, "Snap", ed_.snap)) ed_.snap = !ed_.snap;
        hint(ed_.snap ? "Snap to beats is on. What you choose begins and ends exactly on a line of the picture. From near, there are more lines." : "Snap to beats: let what you choose begin and end exactly on the beat.");
    }

    const Style& s_;
    Editor& ed_;
    Session& v_;
    const Subject& it_;
    bool first_ = true, gap_ = false;  // where the next tool goes
};

/// Play, undo, what is chosen, and zoom.
void topRow(const Style& s, Editor& ed, Session& v, const Subject& it, AudioEngine& engine, float right) {
    const bool chosen = v.selection.frames() > 0;
    if (it.tape) {
        const bool playing = it.tape->playing();
        if (button(s, playing ? "■ Stop###play" : chosen ? "▶ Play this part###play" : "▶ Play###play", playing)) togglePlay(ed, v, it, engine);
        hint(playing ? "Stop here." : chosen ? "Play the chosen part." : "Play from the line on.");
    } else {
        const bool playing = loopPlays(ed, it, engine);
        if (button(s, playing ? "■ Stop###play" : "▶ Play loop###play", playing)) togglePlay(ed, v, it, engine);
        hint(playing ? "Stop this loop. Everything else plays on." : "Play the loop with this take. You hear every edit at once.");
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!v.history.canUndo());
    if (signButton(s, "Undo")) step(ed, v, it, true);
    ImGui::EndDisabled();
    hint("Undo: take the last edit back (" SYNTH_CTRL "+Z). You can go back all the way to the original.");
    ImGui::SameLine();
    ImGui::BeginDisabled(!v.history.canRedo());
    if (signButton(s, "Redo")) step(ed, v, it, false);
    ImGui::EndDisabled();
    hint("Redo: do it again after all (" SYNTH_CTRL "+Y).");

    const float zoomW = 2 * signWidth() + buttonWidth("Show all") + 2 * ImGui::GetStyle().ItemSpacing.x;
    const auto seconds = [&](int64_t frames) { return static_cast<double>(frames) / it.rate; };
    const std::string text = chosen ? timeText(seconds(v.selection.from)) + " to " + timeText(seconds(v.selection.to)) + "  (" + timeText(seconds(v.selection.frames())) + ")"
                                    : timeText(seconds(v.mark)) + " of " + timeText(seconds(soundFrames(v.history.sound())));
    flow(ImGui::CalcTextSize(text.c_str()).x);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(text.c_str());
    flow(zoomW);
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), right - zoomW));
    const double center = chosen ? static_cast<double>(v.selection.from + v.selection.to) * 0.5 : static_cast<double>(v.mark);
    const double inView = center > v.from && center < v.to ? center : 0.5 * (v.from + v.to);
    if (signButton(s, "Zoom out")) zoom(v, inView, 2.0);
    hint("Zoom out: see more of the sound. The mouse wheel does it too.");
    ImGui::SameLine();
    if (signButton(s, "Zoom in")) zoom(v, inView, 0.5);
    hint("Zoom in: look closer. The mouse wheel does it too, and with Shift it moves sideways.");
    ImGui::SameLine();
    if (button(s, "Show all", v.whole)) v.whole = true;
}

/// Where the edits are kept, and the way out.
void bottomRow(const Style& s, Editor& ed, const Session& v, const Subject& it, float width) {
    if (it.tape) {
        ImGui::BeginDisabled(!it.tape->edited());
        if (button(s, "Save as a new recording")) it.tape->saveEdits();
        ImGui::EndDisabled();
        hint("Writes the edited sound into a file of its own, next to the original.");
        flow(buttonWidth("Done"));
    }
    if (button(s, "Done")) ed.open = false;
    hint("Close the editor. Your edits stay.");
    ImGui::PushTextWrapPos(width);
    ImGui::TextDisabled("%s", it.track ? "The take plays with your edits at once. Undo goes back to the original, until you close Synthia."
                              : untouched(v.history.sound()) ? "The original file is never changed."
                                                             : "Not in a file yet. If you go on to something else, your edits are saved as a new recording by themselves.");
    ImGui::PopTextWrapPos();
}

std::string titleOf(const Editor& ed, AudioEngine& engine) {
    const std::string own = ed.track >= 0 ? engine.tracks().track(ed.track).label().name : "";
    if (ed.track >= 0) return "Edit the take of track " + std::to_string(ed.track + 1) + (own.empty() ? "" : " (" + own + ")") + ", loop " + loopName(ed.slot);
    const std::string name = engine.recorder() ? engine.recorder()->chosen().stem().string() : "";
    return "Edit the recording " + name;
}

void open(PanelState& state, int track, int slot) {
    state.soundEditor.open = true;
    state.soundEditor.appeared = true;
    state.soundEditor.track = track;
    state.soundEditor.slot = slot;
}

}  // namespace

void editTake(PanelState& state, int track, int slot) { open(state, track, slot); }

void editMix(PanelState& state) { open(state, -1, 0); }

void drawSoundEditor(const Style& s, PanelState& state, AudioEngine& engine) {
    Editor& ed = state.soundEditor;
    ed.focused = false;
    if (!ed.open) return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float width = std::min(display.x - 2 * s.px, 66.f * s.px);
    ImGui::SetNextWindowPos(ImVec2(0.5f * display.x, 0.45f * display.y), ed.appeared ? ImGuiCond_Always : ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0), ImVec2(width, display.y));
    if (ed.appeared) ImGui::SetNextWindowFocus();
    ed.appeared = false;
    ImGui::PushStyleColor(ImGuiCol_TitleBg, s.theme.control);
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, s.theme.controlHover);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, s.theme.bar);
    ImGui::PushStyleColor(ImGuiCol_Border, s.theme.accent);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, std::max(1.f, 0.08f * s.px));
    // The wheel zooms. Only a very low window can't show everything.
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoScrollWithMouse |
                                   (display.y > 34.f * s.px ? ImGuiWindowFlags_NoScrollbar : 0);
    const std::string title = titleOf(ed, engine) + "###sound editor";
    if (ImGui::Begin(title.c_str(), &ed.open, flags)) {
        explainWindow(s, "edit");
        ImGui::BeginDisabled(s.help || s.mapping);
        Session& session = ed.sessions[{ed.track, ed.slot}];
        const std::optional<Subject> it = ed.track >= 0 ? takeSubject(session, engine, ed.track, ed.slot) : mixSubject(session, engine);
        const float inside = width - 2 * ImGui::GetStyle().WindowPadding.x;
        if (!it) {
            const bool busy = ed.track >= 0 ? engine.tracks().track(ed.track).looper().recording() : engine.recorder() && engine.recorder()->recordingMix();
            ImGui::TextUnformatted(busy ? "Recording. You can edit it when it is finished." : "There is nothing to edit here now.");
            if (button(s, "Done")) ed.open = false;
        } else {
            ed.focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
            fit(session, soundFrames(session.history.sound()), inside);
            topRow(s, ed, session, *it, engine, ImGui::GetCursorPosX() + inside);
            picture(s, ed, session, *it, engine, ImVec2(inside, std::clamp(0.28f * display.y, 5.f * s.px, 14.f * s.px)));
            explain(s, "edit.picture");
            scroller(s, session, inside);
            Tools tools(s, ed, session, *it);
            tools.draw();
            if (ed.focused && !s.help && !s.mapping) {
                tools.keys();
                if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) togglePlay(ed, session, *it, engine);
            }
            ImGui::Separator();
            bottomRow(s, ed, session, *it, ImGui::GetCursorPosX() + inside);
        }
        ImGui::EndDisabled();
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);
}

}  // namespace synth::ui
