// SPDX-License-Identifier: GPL-3.0-or-later
#include "presets/preset_store.h"

#include "core/files.h"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <optional>
#include <system_error>

namespace synth {
namespace fs = std::filesystem;
namespace {

using json = nlohmann::json;
constexpr const char* kInit = "Init";
constexpr const char* kExtension = ".json";
constexpr const char* kSetupFolder = "setups";

// Reading never throws: a missing or wrongly typed field simply counts as absent.

const json& member(const json& o, const char* key) {
    static const json none;
    if (!o.is_object()) return none;
    const auto it = o.find(key);
    return it == o.end() ? none : *it;
}

/// Read a number. Booleans count, because older presets store switches that way.
float number(const json& v, float fallback) {
    if (v.is_boolean()) return v.get<bool>() ? 1.f : 0.f;
    // Numbers that no float can hold would be undefined behavior to convert.
    return v.is_number() ? static_cast<float>(std::clamp(v.get<double>(), -1.0e30, 1.0e30)) : fallback;
}

int integer(const json& v, int fallback, int lo, int hi) {
    const float f = number(v, static_cast<float>(fallback));
    return std::isfinite(f) ? static_cast<int>(std::clamp(f, static_cast<float>(lo), static_cast<float>(hi)))
                            : fallback;
}

json dumpGroup(const ParamOwner& m) {
    json o = json::object();
    for (int i = 0; i < m.paramCount(); ++i) o[m.paramInfo(i).id] = m.param(i);
    return o;
}

void loadGroup(ParamOwner& m, const json& o) {
    for (int i = 0; i < m.paramCount(); ++i) {
        const ParamInfo& p = m.paramInfo(i);
        m.setParam(i, number(member(o, p.id), p.defaultValue));
    }
}

json dumpStep(const SeqStep& s) { return {{"on", s.on}, {"note", s.note}, {"vel", s.vel}, {"gate", s.gate}}; }

SeqStep stepOf(const json& s) {
    return {number(member(s, "on"), 0.f) >= 0.5f, static_cast<uint8_t>(integer(member(s, "note"), 60, 0, 127)),
            static_cast<uint8_t>(integer(member(s, "vel"), 100, 1, 127)), number(member(s, "gate"), 0.5f)};
}

/// The first row is the step itself. The rows above it are its "chord", up to the last one that was ever used,
/// so patterns of single notes look the same as before there were chords.
json dumpSteps(const Sequencer& seq) {
    json steps = json::array();
    for (int i = 0; i < kSeqSteps; ++i) {
        json step = dumpStep(seq.step(i));
        int last = kSeqRows - 1;
        while (last > 0 && seq.step(i, last) == SeqStep{}) --last;
        for (int row = 1; row <= last; ++row) step["chord"].push_back(dumpStep(seq.step(i, row)));
        steps.push_back(std::move(step));
    }
    return steps;
}

void loadSteps(Sequencer& seq, const json& steps) {
    seq.clearSteps();
    if (!steps.is_array()) return;
    for (int i = 0; i < std::min(kSeqSteps, static_cast<int>(steps.size())); ++i) {
        const json& s = steps[static_cast<std::size_t>(i)];
        seq.setStep(i, stepOf(s));
        const json& chord = member(s, "chord");
        const int rows = chord.is_array() ? std::min(kSeqRows - 1, static_cast<int>(chord.size())) : 0;
        for (int row = 0; row < rows; ++row) seq.setStep(i, stepOf(chord[static_cast<std::size_t>(row)]), row + 1);
    }
}

json dumpLoop(const Looper& loop) {
    json notes = json::array();
    for (const LoopNote& n : loop.notes()) notes.push_back({n.start, n.length, n.note, n.velocity});
    json j = dumpGroup(loop);
    j.erase("record");  // a setup never starts recording by itself
    j["notes"] = notes;
    return j;
}

void loadLoop(Looper& loop, const json& j) {
    loadGroup(loop, j);
    loop.setParam(Looper::PRecord, 0.f);
    std::vector<LoopNote> notes;
    const json& list = member(j, "notes");
    for (const json& n : list.is_array() ? list : json::array()) {
        if (!n.is_array() || n.size() != 4) continue;
        constexpr int kLongest = 8 * 4 * kLoopTicks;
        notes.push_back({integer(n[0], 0, 0, kLongest - 1), integer(n[1], kLoopTicks / 4, 1, kLongest),
                         static_cast<uint8_t>(integer(n[2], 60, 0, 127)), static_cast<uint8_t>(integer(n[3], 100, 1, 127))});
    }
    loop.setNotes(notes);
}

json dumpVoice(Voice& v) {
    json j = json::object();
    v.forEachGroup([&](const char* key, ParamOwner& m) { j[key] = dumpGroup(m); });
    j["seq"]["steps"] = dumpSteps(v.seq());
    return j;
}

/// What a voice plays, as opposed to how it sounds: the pattern and the arpeggiator.
json dumpNotes(Voice& v) {
    json j{{"arp", dumpGroup(v.arp())}, {"seq", dumpGroup(v.seq())}};
    j["seq"]["steps"] = dumpSteps(v.seq());
    return j;
}
void loadNotesOf(Voice& v, const json& j) {
    loadGroup(v.arp(), member(j, "arp"));
    loadGroup(v.seq(), member(j, "seq"));
    loadSteps(v.seq(), member(member(j, "seq"), "steps"));
}
bool hasPattern(const json& voice) {
    const json& steps = member(member(voice, "seq"), "steps");
    return steps.is_array() && std::any_of(steps.begin(), steps.end(), [](const json& s) {
        const json& chord = member(s, "chord");
        return stepOf(s).on || (chord.is_array() && std::any_of(chord.begin(), chord.end(), [](const json& c) { return stepOf(c).on; }));
    });
}
bool hasArpeggio(const json& voice) { return number(member(member(voice, "arp"), "on"), 0.f) >= 0.5f; }

constexpr const char* kCountKey = "count";  // the id of NoteSettings::PNotes

/// Load one voice. `j` may be null, which gives the default voice.
/// How many notes the voice plays at once stays as it is when `j` doesn't say, and presets never do.
/// @param withNotes False leaves the pattern and arpeggiator alone, so that they play on without a gap.
void loadVoice(Voice& v, const json& j, bool withNotes = true) {
    const float count = v.notes().param(NoteSettings::PNotes);
    v.forEachGroup([&](const char* key, ParamOwner& m) {
        if (&m != &v.arp() && &m != &v.seq()) loadGroup(m, member(j, key));
    });
    v.notes().setParam(NoteSettings::PNotes, number(member(member(j, "notes"), kCountKey), count));
    if (withNotes) loadNotesOf(v, j);
    // Presets from before the "notes" group kept these two next to the modules.
    if (member(j, "notes").is_null()) {
        v.notes().setParam(NoteSettings::PTrigger, number(member(j, "legato"), 0.f));
        v.notes().setParam(NoteSettings::PGlide, number(member(j, "glide"), 0.f));
    }
}

void applyJson(AudioEngine& eng, const json& j) {
    VoiceManager& voices = eng.voices();
    voices.setVoiceCount(integer(member(j, "voices"), 2, 1, kMaxVoices));
    voices.setRouting(static_cast<Routing>(integer(member(j, "routing"), 0, 0, kRoutingCount - 1)));
    eng.clock().setBpm(number(member(j, "bpm"), 120.f));

    const json& mixer = member(j, "mixer");
    const auto item = [](const json& list, int i) -> const json& {
        static const json none;
        return list.is_array() && i < static_cast<int>(list.size()) ? list[static_cast<std::size_t>(i)] : none;
    };
    voices.mixer().setMasterDb(number(member(mixer, "master"), 0.f));
    for (int i = 0; i < kMaxVoices; ++i) {
        voices.mixer().setVoiceLevelDb(i, number(item(member(mixer, "levels"), i), 0.f));
        voices.mixer().setVoicePan(i, number(item(member(mixer, "pans"), i), 0.f));
        voices.mixer().setMuted(i, number(item(member(mixer, "mutes"), i), 0.f) >= 0.5f);
        voices.mixer().setSoloed(i, number(item(member(mixer, "solos"), i), 0.f) >= 0.5f);
        voices.voice(i).notes().setParam(NoteSettings::PNotes, 1.f);  // files from before there were chords don't say
        loadVoice(voices.voice(i), item(member(j, "voice"), i));
        loadLoop(voices.voice(i).looper(), member(item(member(j, "voice"), i), "loop"));
    }
}

/// What the lists need to know about a file.
struct FileFacts {
    PresetKind kind = PresetKind::Sound;
    int category = -1;  // -1 when it names none that we know
};

FileFacts factsOf(const fs::path& path) {
    const auto text = readTextFile(path);
    const json j = json::parse(text.value_or(""), nullptr, false);
    const bool setup = number(member(j, "setup"), 0.f) >= 0.5f || number(member(j, "voices"), 1.f) > 1.f;
    const json& name = member(j, "category");
    const auto it = name.is_string() ? std::find(kPresetCategories.begin(), kPresetCategories.end(), name.get_ref<const std::string&>())
                                     : kPresetCategories.end();
    return {setup ? PresetKind::Setup : PresetKind::Sound,
            it == kPresetCategories.end() ? -1 : static_cast<int>(it - kPresetCategories.begin())};
}

/// Replacing broken text beats throwing: a name may come from a file name in any encoding.
std::string textOf(const json& j) { return j.dump(1, ' ', false, json::error_handler_t::replace); }

/// Return the names that a setup gives its voices. Voices without one are called after the setup.
VoiceNames voiceNamesIn(const std::string& jsonText, const std::string& setup) {
    VoiceNames names;
    const json j = json::parse(jsonText, nullptr, false);
    const json& list = member(j, "voice");
    for (std::size_t i = 0; i < names.size(); ++i) {
        const bool given = list.is_array() && i < list.size();
        const json& name = given ? member(list[i], "name") : json();
        names[i] = name.is_string() ? name.get<std::string>() : given ? setup : kInit;
    }
    return names;
}

bool isPreset(const json& j) { return j.is_object() && (j.contains("voice") || j.contains("name")); }

/// Return the voice in a preset file, or null.
json voiceIn(const std::string& jsonText) {
    const json j = json::parse(jsonText, nullptr, false);
    const json& list = member(j, "voice");
    return list.is_array() && !list.empty() ? list[0] : json();
}
/// Return a voice without what it plays.
json soundIn(const std::string& jsonText) {
    json v = voiceIn(jsonText);
    if (v.is_object()) {
        v.erase("arp");
        v.erase("seq");
    }
    return v;
}

/// Alphabetical order without regard to case.
bool before(const std::string& a, const std::string& b) {
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(), [](unsigned char x, unsigned char y) {
        return std::tolower(x) < std::tolower(y);
    });
}

}  // namespace

std::string dumpPreset(Voice& voice, const std::string& name, int category) {
    json sound = dumpVoice(voice);
    sound["notes"].erase(kCountKey);  // it belongs to the track, like the loop
    return textOf({{"name", name},
                   {"category", kPresetCategories[static_cast<std::size_t>(std::clamp(category, 0, kOtherCategory))]},
                   {"voice", json::array({sound})}});
}

bool applyPreset(Voice& voice, const std::string& jsonText) {
    const json j = json::parse(jsonText, nullptr, false);
    if (!isPreset(j)) return false;
    loadVoice(voice, voiceIn(jsonText));
    return true;
}

void applyDefaults(AudioEngine& eng) { applyJson(eng, json::object()); }

std::string dumpSetup(AudioEngine& eng, const std::string& name, const VoiceNames& names) {
    VoiceManager& vm = eng.voices();
    json voices = json::array(), levels = json::array(), pans = json::array(), mutes = json::array(), solos = json::array();
    for (int i = 0; i < kMaxVoices; ++i) {
        voices.push_back(dumpVoice(vm.voice(i)));
        voices.back()["name"] = names[static_cast<std::size_t>(i)];
        voices.back()["loop"] = dumpLoop(vm.voice(i).looper());
        mutes.push_back(vm.mixer().muted(i));
        solos.push_back(vm.mixer().soloed(i));
        levels.push_back(vm.mixer().voiceLevelDb(i));
        pans.push_back(vm.mixer().voicePan(i));
    }
    return textOf({
        {"name", name},
        {"setup", true},
        {"voices", vm.voiceCount()},
        {"routing", static_cast<int>(vm.routing())},
        {"bpm", eng.clock().bpm()},
        {"mixer", {{"master", vm.mixer().masterDb()}, {"levels", levels}, {"pans", pans}, {"mutes", mutes}, {"solos", solos}}},
        {"voice", voices},
    });
}

bool applySetup(AudioEngine& eng, const std::string& jsonText) {
    const json j = json::parse(jsonText, nullptr, false);
    if (!j.is_object()) return false;
    if (!j.contains("voice") && !j.contains("voices") && !j.contains("name")) return false;
    applyJson(eng, j);
    return true;
}

const char* presetMessage(PresetResult r) {
    switch (r) {
        case PresetResult::Ok: return "";
        case PresetResult::BadName: return "That name can't be used. Leave out / and a leading dot.";
        case PresetResult::NotFound: return "That file no longer exists.";
        case PresetResult::AlreadyExists: return "You already have one with that name.";
        case PresetResult::FactoryPreset: return "Built-in sounds can't be renamed or deleted. Use Save as.";
        case PresetResult::Unreadable: return "That file is damaged.";
        case PresetResult::WriteFailed: return "It couldn't be written. Is the disk full?";
    }
    return "";
}

bool validPresetName(const std::string& name) {
    if (name.empty() || name.size() > 100 || name.front() == '.' || name.front() == ' ' || name.back() == ' ')
        return false;
    return std::none_of(name.begin(), name.end(),
                        [](char c) { return c == '/' || c == '\\' || static_cast<unsigned char>(c) < 32; });
}

PresetStore::PresetStore(fs::path factoryDir, fs::path userDir)
    : factoryDir_(std::move(factoryDir)), userDir_(std::move(userDir)) {
    scan();
}

void PresetStore::scan() {
    std::map<std::string, PresetEntry> sounds{{kInit, {kInit, kOtherCategory, false, {}}}}, setups;
    // The user's folders come second, so an own file takes the place of the factory one. An own preset that
    // was saved before there were categories stays in the category of the preset that it replaces.
    for (const bool own : {false, true}) {
        const fs::path& top = own ? userDir_ : factoryDir_;
        for (const fs::path& dir : {top, top / kSetupFolder}) {
            std::error_code ec;
            for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
                const std::string name = it->path().stem().string();
                std::error_code unreadable;
                if (it->path().extension() != kExtension || !validPresetName(name) || !it->is_regular_file(unreadable)) continue;
                const FileFacts facts = factsOf(it->path());
                const bool setup = facts.kind == PresetKind::Setup || dir != top;
                PresetEntry& e = (setup ? setups : sounds)[name];
                e = {name, facts.category >= 0 ? facts.category : e.category, own, it->path()};
            }
        }
    }
    const auto listed = [](const std::map<std::string, PresetEntry>& found) {
        std::vector<PresetEntry> list;
        for (const auto& [name, entry] : found) list.push_back(entry);
        std::stable_sort(list.begin(), list.end(), [](const PresetEntry& a, const PresetEntry& b) {
            if ((a.name == kInit) != (b.name == kInit)) return a.name == kInit;
            return a.category != b.category ? a.category < b.category : before(a.name, b.name);
        });
        return list;
    };
    sounds_ = listed(sounds);
    for (auto& [name, entry] : setups) entry.category = kOtherCategory;
    setups_ = listed(setups);
}

const PresetEntry* PresetStore::find(PresetKind kind, const std::string& name) const {
    const std::vector<PresetEntry>& list = kind == PresetKind::Sound ? sounds_ : setups_;
    const auto it = std::find_if(list.begin(), list.end(), [&](const PresetEntry& e) { return e.name == name; });
    return it == list.end() ? nullptr : &*it;
}

bool PresetStore::isOwn(PresetKind kind, const std::string& name) const {
    const PresetEntry* e = find(kind, name);
    return e && e->own;
}

fs::path PresetStore::userPath(PresetKind kind, const std::string& name) const {
    // An own file that already exists is written where it is. Older versions kept setups among the presets.
    if (const PresetEntry* e = find(kind, name); e && e->own) return e->path;
    return (kind == PresetKind::Sound ? userDir_ : userDir_ / kSetupFolder) / (name + kExtension);
}

// --- One voice ---------------------------------------------------------------------------------

int PresetStore::index(int voice) const {
    const PresetEntry* e = find(PresetKind::Sound, current(voice));
    return e ? static_cast<int>(e - sounds_.data()) : 0;
}

PresetResult PresetStore::load(AudioEngine& eng, int voice, const std::string& name, bool fresh) {
    const PresetEntry* e = find(PresetKind::Sound, name);
    if (!e) return PresetResult::NotFound;
    Voice& v = eng.voices().voice(voice);
    Slot& s = slot(voice);
    const auto text = e->path.empty() ? std::optional<std::string>(R"({"name":"Init"})") : readTextFile(e->path);
    std::error_code ec;
    if (!text && !fs::exists(e->path, ec)) return PresetResult::NotFound;
    if (!text || !isPreset(json::parse(*text, nullptr, false))) return PresetResult::Unreadable;

    const json next = voiceIn(*text), now = dumpNotes(v);
    const bool changed = !s.notes.empty() && textOf(now) != s.notes;
    const bool keep = !fresh && ((changed && (hasPattern(now) || hasArpeggio(now))) || (hasPattern(now) && !hasPattern(next)));
    const bool loses = keep ? soundEdited(eng, voice) : edited(eng, voice);
    const Snapshot replaced = loses ? Snapshot{s.name, dumpPreset(v)} : s.replaced;
    const std::string notes = s.notes;
    if (fresh) v.notes().setParam(NoteSettings::PNotes, 1.f);
    loadVoice(v, next, !keep);
    s = {name, dumpPreset(v), replaced, keep ? notes : textOf(dumpNotes(v)), keep, keep && (hasPattern(next) || hasArpeggio(next))};
    return PresetResult::Ok;
}

PresetResult PresetStore::loadNotes(AudioEngine& eng, int voice) {
    const PresetEntry* e = find(PresetKind::Sound, current(voice));
    if (!e) return PresetResult::NotFound;
    const auto text = e->path.empty() ? std::optional<std::string>("{}") : readTextFile(e->path);
    if (!text) return PresetResult::NotFound;
    Voice& v = eng.voices().voice(voice);
    Slot& s = slot(voice);
    if (textOf(dumpNotes(v)) != s.notes) s.replaced = {s.name, dumpPreset(v)};
    const bool sound = soundEdited(eng, voice);
    loadNotesOf(v, voiceIn(*text));
    s.notes = textOf(dumpNotes(v));
    s.kept = s.otherNotes = false;
    if (!sound) s.clean = dumpPreset(v);
    return PresetResult::Ok;
}

PresetResult PresetStore::step(AudioEngine& eng, int voice, int offset) {
    const int n = static_cast<int>(sounds_.size());
    const int i = ((index(voice) + offset) % n + n) % n;
    return load(eng, voice, sounds_[static_cast<std::size_t>(i)].name);
}

PresetResult PresetStore::save(AudioEngine& eng, int voice, const std::string& name, bool replace, int category) {
    if (!validPresetName(name)) return PresetResult::BadName;
    if (!replace && isOwn(PresetKind::Sound, name)) return PresetResult::AlreadyExists;
    if (category < 0) category = sounds_[static_cast<std::size_t>(index(voice))].category;
    Voice& v = eng.voices().voice(voice);
    if (!writeTextFile(userPath(PresetKind::Sound, name), dumpPreset(v, name, category))) return PresetResult::WriteFailed;
    slot(voice).name = name;
    slot(voice).clean = dumpPreset(v);
    slot(voice).notes = textOf(dumpNotes(v));
    slot(voice).kept = slot(voice).otherNotes = false;
    scan();
    return PresetResult::Ok;
}

bool PresetStore::edited(AudioEngine& eng, int voice) const {
    return !slot(voice).clean.empty() && dumpPreset(eng.voices().voice(voice)) != slot(voice).clean;
}

bool PresetStore::soundEdited(AudioEngine& eng, int voice) const {
    return !slot(voice).clean.empty() && soundIn(dumpPreset(eng.voices().voice(voice))) != soundIn(slot(voice).clean);
}

void PresetStore::recover(AudioEngine& eng, int voice) {
    Slot& s = slot(voice);
    if (s.replaced.name.empty()) return;
    Voice& v = eng.voices().voice(voice);
    const Snapshot back = s.replaced;
    const Snapshot now = edited(eng, voice) ? Snapshot{s.name, dumpPreset(v)} : Snapshot{};
    applyPreset(v, back.text);
    s = {back.name, "changed", now, "changed"};  // no preset looks like "changed", so the sound counts as edited until it is saved
}

// --- All voices --------------------------------------------------------------------------------

PresetStore::Everything PresetStore::everything(AudioEngine& eng) const { return {setup_, dumpSetup(eng), slots_}; }

/// Remember the voices before they are replaced together. When nothing changed since the last time, what is
/// remembered already is worth more.
void PresetStore::keepVoices(AudioEngine& eng) {
    if (!cleanVoices_.empty() && dumpSetup(eng) != cleanVoices_) before_ = everything(eng);
}

void PresetStore::voicesReplaced(AudioEngine& eng) {
    cleanVoices_ = dumpSetup(eng);
    for (int i = 0; i < kMaxVoices; ++i) {
        slot(i).clean = dumpPreset(eng.voices().voice(i));
        slot(i).notes = textOf(dumpNotes(eng.voices().voice(i)));
    }
}

PresetResult PresetStore::loadSetup(AudioEngine& eng, const std::string& name) {
    const PresetEntry* e = find(PresetKind::Setup, name);
    if (!e) return PresetResult::NotFound;
    const auto text = readTextFile(e->path);
    if (!text || !json::parse(*text, nullptr, false).is_object()) return PresetResult::Unreadable;
    keepVoices(eng);
    if (!applySetup(eng, *text)) return PresetResult::Unreadable;
    const VoiceNames names = voiceNamesIn(*text, name);
    slots_ = Slots{};
    for (int i = 0; i < kMaxVoices; ++i) slot(i).name = names[static_cast<std::size_t>(i)];
    setup_ = name;
    voicesReplaced(eng);
    eng.voices().setSelected(0);
    return PresetResult::Ok;
}

PresetResult PresetStore::saveSetup(AudioEngine& eng, const std::string& name, bool replace) {
    if (!validPresetName(name)) return PresetResult::BadName;
    if (!replace && isOwn(PresetKind::Setup, name)) return PresetResult::AlreadyExists;
    VoiceNames names;
    for (std::size_t i = 0; i < names.size(); ++i) names[i] = slots_[i].name;
    if (!writeTextFile(userPath(PresetKind::Setup, name), dumpSetup(eng, name, names))) return PresetResult::WriteFailed;
    setup_ = name;
    cleanVoices_ = dumpSetup(eng);
    scan();
    return PresetResult::Ok;
}

void PresetStore::clear(AudioEngine& eng) {
    keepVoices(eng);
    applyDefaults(eng);
    eng.voices().setVoiceCount(1);
    eng.voices().setRouting(Routing::Selected);
    slots_ = Slots{};
    setup_.clear();
    eng.voices().voice(0).seq().setRecording(false);
    voicesReplaced(eng);
}

void PresetStore::removeVoice(AudioEngine& eng, int voice) {
    VoiceManager& vm = eng.voices();
    FinalMixer& mix = vm.mixer();
    const int last = vm.voiceCount() - 1;
    if (last < 1 || voice < 0 || voice > last) return;
    for (int i = 0; i < kMaxVoices; ++i) vm.voice(i).seq().setRecording(false);  // keys must not fill another track
    struct Track {
        json voice, loop;
        float level, pan;
        bool muted, soloed;
        Slot slot;
    };
    const auto take = [&](int i) {
        return Track{dumpVoice(vm.voice(i)), dumpLoop(vm.voice(i).looper()), mix.voiceLevelDb(i), mix.voicePan(i),
                     mix.muted(i), mix.soloed(i), slot(i)};
    };
    const auto put = [&](int i, const Track& t) {
        loadVoice(vm.voice(i), t.voice);
        loadLoop(vm.voice(i).looper(), t.loop);
        mix.setVoiceLevelDb(i, t.level);
        mix.setVoicePan(i, t.pan);
        mix.setMuted(i, t.muted);
        mix.setSoloed(i, t.soloed);
        slot(i) = t.slot;
    };
    // The voices behind it move up. The removed one goes last, so adding a voice brings it back.
    const Track removed = take(voice);
    const int selected = vm.selectedIndex();
    for (int i = voice; i < last; ++i) put(i, take(i + 1));
    if (voice < last) put(last, removed);
    vm.setVoiceCount(last);
    vm.setSelected(selected > voice ? selected - 1 : selected);
}

void PresetStore::restoreVoices(AudioEngine& eng) {
    if (!canRestoreVoices()) return;
    const Everything back = before_;
    before_ = everything(eng);
    applySetup(eng, back.text);
    slots_ = back.slots;
    setup_ = back.setup;
    cleanVoices_ = "changed";
}

// --- Files -------------------------------------------------------------------------------------

PresetResult PresetStore::loadNamed(AudioEngine& eng, const std::string& name) {
    return find(PresetKind::Sound, name) ? load(eng, 0, name, true) : loadSetup(eng, name);
}

PresetResult PresetStore::setCategory(const std::string& name, int category) {
    const PresetEntry* e = find(PresetKind::Sound, name);
    if (!e) return PresetResult::NotFound;
    if (!e->own) return PresetResult::FactoryPreset;
    const auto text = readTextFile(e->path);
    json j = json::parse(text.value_or(""), nullptr, false);
    if (!j.is_object()) return PresetResult::Unreadable;
    j["category"] = kPresetCategories[static_cast<std::size_t>(std::clamp(category, 0, kOtherCategory))];
    if (!writeTextFile(e->path, textOf(j))) return PresetResult::WriteFailed;
    scan();
    return PresetResult::Ok;
}

PresetResult PresetStore::rename(PresetKind kind, const std::string& from, const std::string& to) {
    if (!validPresetName(to)) return PresetResult::BadName;
    const PresetEntry* e = find(kind, from);
    if (!e) return PresetResult::NotFound;
    if (!e->own) return PresetResult::FactoryPreset;
    if (from == to) return PresetResult::Ok;
    if (isOwn(kind, to)) return PresetResult::AlreadyExists;
    const fs::path target = e->path.parent_path() / (to + kExtension);
    std::error_code ec;
    if (fs::exists(target, ec)) return PresetResult::AlreadyExists;
    fs::rename(e->path, target, ec);
    if (ec) return PresetResult::WriteFailed;
    if (kind == PresetKind::Setup && setup_ == from) setup_ = to;
    for (Slot& s : slots_)
        if (kind == PresetKind::Sound && s.name == from) s.name = to;
    scan();
    return PresetResult::Ok;
}

PresetResult PresetStore::remove(PresetKind kind, const std::string& name) {
    const PresetEntry* e = find(kind, name);
    if (!e) return PresetResult::NotFound;
    if (!e->own) return PresetResult::FactoryPreset;
    std::error_code ec;
    fs::remove(e->path, ec);
    if (ec) return PresetResult::WriteFailed;
    scan();
    if (kind == PresetKind::Setup && setup_ == name && !find(kind, name)) setup_.clear();
    return PresetResult::Ok;
}

}  // namespace synth
