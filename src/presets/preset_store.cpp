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
constexpr const char* kFirstMicPreset = "Clean Voice";

/// The folder beside a setup's file with the takes that it names.
fs::path takesFolder(const fs::path& setup) { return fs::path(setup).replace_extension(".takes"); }

/// Delete the takes in a folder that aren't among `wanted`, and the folder too when that leaves it empty. Other files
/// stay.
void dropOtherTakes(const fs::path& folder, const Takes& wanted) {
    std::error_code ec;
    std::vector<fs::path> old;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == ".wav" && validTakeId(it->path().stem().string()) && !wanted.count(it->path().stem().string())) old.push_back(it->path());
    for (const fs::path& path : old) fs::remove(path, ec);
    fs::remove(folder, ec);  // does nothing while something is in it
}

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

json dumpLoopNotes(const Looper& loop, int slot) {
    json notes = json::array();
    for (const LoopNote& n : loop.notes(slot)) notes.push_back({n.start, n.length, n.note, n.velocity});
    return notes;
}

json dumpTake(const TakePtr& take) { return {{"id", take->id()}, {"bpm", take->bpm()}}; }

/// The chosen loop comes first, as when there was only one. "others" has the rest, by their letters.
/// The loops of a mic track have a take each instead of notes.
json dumpLoop(Track& track) {
    const Looper& loop = track.looper();
    const auto take = [&](int k) { return track.mic().on() ? track.mic().takes().get(k) : nullptr; };
    json j = dumpGroup(loop);
    j.erase("record");  // a setup never starts recording by itself
    j["notes"] = dumpLoopNotes(loop, loop.slot());
    if (const TakePtr t = take(loop.slot())) j["take"] = dumpTake(t);
    if (loop.slot() > 0) j["slot"] = loopName(loop.slot());
    for (int k = 0; k < kLoopSlots; ++k) {
        const TakePtr t = take(k);
        const bool used = t || loop.size(k) > 0 || loop.barsChoice(k) != 1 || loop.quantizeChoice(k) != 2;
        if (k == loop.slot() || !used) continue;
        j["others"][loopName(k)] = {{"bars", loop.barsChoice(k)}, {"quantize", loop.quantizeChoice(k)}, {"notes", dumpLoopNotes(loop, k)}};
        if (t) j["others"][loopName(k)]["take"] = dumpTake(t);
    }
    return j;
}

void loadLoopNotes(Looper& loop, int slot, const json& list) {
    std::vector<LoopNote> notes;
    for (const json& n : list.is_array() ? list : json::array()) {
        if (!n.is_array() || n.size() != 4) continue;
        constexpr int kLongest = kLoopBars[kLoopBarCount - 1] * 4 * kLoopTicks;
        notes.push_back({integer(n[0], 0, 0, kLongest - 1), integer(n[1], kLoopTicks / 4, 1, kLongest),
                         static_cast<uint8_t>(integer(n[2], 60, 0, 127)), static_cast<uint8_t>(integer(n[3], 100, 1, 127))});
    }
    loop.setNotes(slot, notes);
}

void loadLoop(Track& track, const json& j, const Takes& takes) {
    Looper& loop = track.looper();
    std::array<TakePtr, kLoopSlots> found{};
    const auto takeOf = [&](const json& of) {
        const json& id = member(member(of, "take"), "id");
        const auto it = id.is_string() ? takes.find(id.get<std::string>()) : takes.end();
        return it == takes.end() ? nullptr : it->second;
    };
    loop.setParam(Looper::PRecord, 0.f);
    const json& chosen = member(j, "slot");
    const std::string letter = chosen.is_string() ? chosen.get<std::string>() : "A";
    int slot = 0;
    for (int k = 0; k < kLoopSlots; ++k)
        if (letter == loopName(k)) slot = k;
    loop.select(slot);
    loadGroup(loop, j);
    loop.setParam(Looper::PRecord, 0.f);
    loadLoopNotes(loop, slot, member(j, "notes"));
    found[static_cast<std::size_t>(slot)] = takeOf(j);
    for (int k = 0; k < kLoopSlots; ++k) {
        if (k == slot) continue;
        const json& other = member(member(j, "others"), loopName(k));
        loop.setLength(k, integer(member(other, "bars"), 1, 0, kLoopBarCount - 1), integer(member(other, "quantize"), 2, 0, 3));
        loadLoopNotes(loop, k, member(other, "notes"));
        found[static_cast<std::size_t>(k)] = takeOf(other);
    }
    track.mic().takes().setAll(found);
}

/// Return what a block has beyond the usual, or nothing.
json dumpShape(const ClipShape& s) {
    json j = json::object();
    if (s.fadeIn) j["fade_in"] = s.fadeIn;
    if (s.fadeOut) j["fade_out"] = s.fadeOut;
    if (s.levelDb != 0.f) j["level"] = s.levelDb;
    if (s.filterFrom != 0.f || s.filterTo != 0.f) j["filter"] = {s.filterFrom, s.filterTo};
    if (s.panFrom != 0.f || s.panTo != 0.f) j["pan"] = {s.panFrom, s.panTo};
    return j;
}
ClipShape shapeIn(const json& j) {
    const auto of = [&](const char* key, std::size_t i) {
        const json& pair = member(j, key);
        return pair.is_array() && pair.size() == 2 ? number(pair[i], 0.f) : 0.f;
    };
    constexpr int kMost = kSongBars * kSixteenths;
    return {integer(member(j, "fade_in"), 0, 0, kMost), integer(member(j, "fade_out"), 0, 0, kMost), number(member(j, "level"), 0.f), of("filter", 0), of("filter", 1), of("pan", 0), of("pan", 1)};
}

/// Blocks are [first bar, bars, loop], with bars counted from 0, and 8 for the sequencer. A fourth part holds fades
/// and the like, if there are any.
json dumpLane(const SongLane& lane) {
    json out = json::array();
    for (const SongBlock& b : lane.blocks()) {
        out.push_back({b.start, b.length, b.source});
        if (const json shape = dumpShape(b.shape); !shape.empty()) out.back().push_back(shape);
    }
    return out;
}

/// Keyframes are [sixteenths from the beginning, decibels].
json dumpKeys(const FaderKeys& keys) {
    json out = json::array();
    for (const FaderKey& k : keys) out.push_back({k.at, std::round(10.0 * static_cast<double>(k.db)) / 10.0});
    return out;
}
FaderKeys keysIn(const json& list) {
    FaderKeys out;
    for (const json& k : list.is_array() ? list : json::array())
        if (k.is_array() && k.size() == 2) out.push_back({integer(k[0], 0, 0, kLastFaderPlace), number(k[1], 0.f)});
    return out;
}

void loadLane(SongLane& lane, const json& list) {
    SongBlocks blocks;
    for (const json& b : list.is_array() ? list : json::array())
        if (b.is_array() && (b.size() == 3 || b.size() == 4))
            blocks.push_back({integer(b[0], 0, 0, kSongBars - 1), integer(b[1], 1, 1, kSongBars), integer(b[2], 0, 0, kSongSequencer), b.size() == 4 ? shapeIn(b[3]) : ClipShape{}});
    lane.set(blocks);
}

json dumpSong(const Song& song) {
    json lanes = json::array();
    for (int t = 0; t < Song::kLanes; ++t) lanes.push_back(dumpLane(song.lane(t)));
    json j{{"on", song.on()}, {"repeat", song.repeats()}, {"tracks", lanes}};
    json faders = json::array();
    bool any = false;
    for (int i = 0; i <= kMasterFader; ++i) {  // the last one is the full mix
        faders.push_back(dumpKeys(song.fader(i).keys()));
        any = any || !faders.back().empty();
    }
    if (any) j["faders"] = faders;
    return j;
}

void loadSong(Song& song, const json& j) {
    song.setOn(number(member(j, "on"), 0.f) >= 0.5f);
    song.setRepeats(number(member(j, "repeat"), 0.f) >= 0.5f);
    song.setStartBar(0);
    const json& lanes = member(j, "tracks");
    for (int t = 0; t < Song::kLanes; ++t) {
        const bool given = lanes.is_array() && static_cast<std::size_t>(t) < lanes.size();
        loadLane(song.lane(t), given ? lanes[static_cast<std::size_t>(t)] : json());
    }
    song.setRecordsFaders(false);
    const json& faders = member(j, "faders");
    for (int i = 0; i <= kMasterFader; ++i) {
        const bool given = faders.is_array() && static_cast<std::size_t>(i) < faders.size();
        song.fader(i).set(keysIn(given ? faders[static_cast<std::size_t>(i)] : json()));
    }
}

json dumpTrack(Track& v) {
    json j = json::object();
    v.forEachGroup([&](const char* key, ParamOwner& m) { j[key] = dumpGroup(m); });
    j["seq"]["steps"] = dumpSteps(v.seq());
    return j;
}

/// What a track plays, as opposed to how it sounds: the pattern and the arpeggiator.
json dumpNotes(Track& v) {
    json j{{"arp", dumpGroup(v.arp())}, {"seq", dumpGroup(v.seq())}};
    j["seq"]["steps"] = dumpSteps(v.seq());
    return j;
}
void loadNotesOf(Track& v, const json& j) {
    loadGroup(v.arp(), member(j, "arp"));
    loadGroup(v.seq(), member(j, "seq"));
    loadSteps(v.seq(), member(member(j, "seq"), "steps"));
}
bool hasPattern(const json& track) {
    const json& steps = member(member(track, "seq"), "steps");
    return steps.is_array() && std::any_of(steps.begin(), steps.end(), [](const json& s) {
        const json& chord = member(s, "chord");
        return stepOf(s).on || (chord.is_array() && std::any_of(chord.begin(), chord.end(), [](const json& c) { return stepOf(c).on; }));
    });
}
bool hasArpeggio(const json& track) { return number(member(member(track, "arp"), "on"), 0.f) >= 0.5f; }

constexpr const char* kCountKey = "count";  // the id of NoteSettings::PNotes

/// Load one track. `j` may be null, which gives the default track.
/// How many notes the track plays at once stays as it is when `j` doesn't say, and presets never do.
/// @param withNotes False leaves the pattern and arpeggiator alone, so that they play on without a gap.
void loadTrack(Track& v, const json& j, bool withNotes = true) {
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

/// A track that isn't from the microphone doesn't mention it, so its files look as they always did.
void dumpKind(json& j, Track& v) {
    if (v.mic().on()) j["mic"] = true;
}
void loadKind(Track& v, const json& j) {
    v.mic().setOn(number(member(j, "mic"), 0.f) >= 0.5f);
    v.mic().setHears(false);
}

/// Text from a file, made fit for a field with one line.
std::string line(const json& text, std::size_t most) {
    if (!text.is_string()) return {};
    std::string s = text.get<std::string>();
    std::replace_if(s.begin(), s.end(), [](unsigned char c) { return c < 0x20; }, ' ');
    if (s.size() <= most) return s;
    // A letter may take several bytes. Those behind its first one begin with the bits 10.
    std::size_t end = most;
    while (end > 0 && (static_cast<unsigned char>(s[end]) & 0xC0) == 0x80) --end;
    s.resize(end);
    return s;
}

/// The user's words about a track. "name" is that of its preset in all files, so these are called differently.
void dumpLabel(json& j, const Track& v) {
    if (!v.label().name.empty()) j["title"] = v.label().name;
    if (!v.label().remark.empty()) j["remark"] = v.label().remark;
    if (v.label().color) j["color"] = colorText(*v.label().color);
}
void loadLabel(Track& v, const json& j) {
    v.label() = {line(member(j, "title"), TrackLabel::kNameMost), line(member(j, "remark"), TrackLabel::kRemarkMost), parseColor(line(member(j, "color"), 7))};
}

/// The colors of the first `count` tracks, but one.
std::vector<Rgb> otherColors(TrackManager& tracks, int count, int but) {
    std::vector<Rgb> out;
    for (int i = 0; i < count; ++i)
        if (const auto c = tracks.track(i).label().color; c && i != but) out.push_back(*c);
    return out;
}

/// Give a track that is new here a color, if it has none or another track has the same.
void giveNewColor(TrackManager& tracks, int track) {
    const std::vector<Rgb> others = otherColors(tracks, tracks.trackCount(), track);
    std::optional<Rgb>& own = tracks.track(track).label().color;
    if (!own || std::find(others.begin(), others.end(), *own) != others.end()) own = spareColor(others);
}

void applyJson(AudioEngine& eng, const json& j, const Takes& takes) {
    TrackManager& tracks = eng.tracks();
    tracks.setTrackCount(integer(member(j, "voices"), 2, 1, kMaxTracks));
    tracks.setRouting(static_cast<Routing>(integer(member(j, "routing"), 0, 0, kRoutingCount - 1)));
    eng.clock().setBpm(number(member(j, "bpm"), 120.f));
    loadSong(eng.song(), member(j, "song"));

    const json& mixer = member(j, "mixer");
    const auto item = [](const json& list, int i) -> const json& {
        static const json none;
        return list.is_array() && i < static_cast<int>(list.size()) ? list[static_cast<std::size_t>(i)] : none;
    };
    tracks.mixer().setMasterDb(number(member(mixer, "master"), 0.f));
    for (int i = 0; i < kMaxTracks; ++i) {
        tracks.mixer().setTrackLevelDb(i, number(item(member(mixer, "levels"), i), 0.f));
        tracks.mixer().setTrackPan(i, number(item(member(mixer, "pans"), i), 0.f));
        tracks.mixer().setMuted(i, number(item(member(mixer, "mutes"), i), 0.f) >= 0.5f);
        tracks.mixer().setSoloed(i, number(item(member(mixer, "solos"), i), 0.f) >= 0.5f);
        tracks.track(i).notes().setParam(NoteSettings::PNotes, 1.f);  // files from before there were chords don't say
        loadTrack(tracks.track(i), item(member(j, "voice"), i));
        loadKind(tracks.track(i), item(member(j, "voice"), i));
        loadLabel(tracks.track(i), item(member(j, "voice"), i));
        loadLoop(tracks.track(i), member(item(member(j, "voice"), i), "loop"), takes);
    }
    // Files from before there were colors have none. Two tracks with the same one were made so by the user.
    for (int i = 0; i < kMaxTracks; ++i)
        if (std::optional<Rgb>& own = tracks.track(i).label().color; !own) own = spareColor(otherColors(tracks, kMaxTracks, i));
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

/// Return the names that a setup gives its tracks. Tracks without one are called after the setup.
TrackNames trackNamesIn(const std::string& jsonText, const std::string& setup) {
    TrackNames names;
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

/// Return the track in a preset file, or null.
json trackIn(const std::string& jsonText) {
    const json j = json::parse(jsonText, nullptr, false);
    const json& list = member(j, "voice");
    return list.is_array() && !list.empty() ? list[0] : json();
}
/// Return a track without what it plays.
json soundIn(const std::string& jsonText) {
    json v = trackIn(jsonText);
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

std::string dumpPreset(Track& track, const std::string& name, int category) {
    json sound = dumpTrack(track);
    sound["notes"].erase(kCountKey);  // it belongs to the track, like the loop
    return textOf({{"name", name},
                   {"category", kPresetCategories[static_cast<std::size_t>(std::clamp(category, 0, kOtherCategory))]},
                   {"voice", json::array({sound})}});
}

bool applyPreset(Track& track, const std::string& jsonText) {
    const json j = json::parse(jsonText, nullptr, false);
    if (!isPreset(j)) return false;
    loadTrack(track, trackIn(jsonText));
    return true;
}

void applyDefaults(AudioEngine& eng) { applyJson(eng, json::object(), {}); }

namespace {
/// Where a fader stands, or what its keyframes want at bar 1. Otherwise the same song would be saved with other numbers
/// depending on where it was stopped.
float restingDb(AudioEngine& eng, int fader) {
    const float now = eng.tracks().mixer().faderDb(fader);
    return eng.song().on() ? eng.song().fader(fader).at(0.0).value_or(now) : now;
}
}  // namespace

std::string dumpSetup(AudioEngine& eng, const std::string& name, const TrackNames& names) {
    TrackManager& vm = eng.tracks();
    json tracks = json::array(), levels = json::array(), pans = json::array(), mutes = json::array(), solos = json::array();
    for (int i = 0; i < kMaxTracks; ++i) {
        tracks.push_back(dumpTrack(vm.track(i)));
        tracks.back()["name"] = names[static_cast<std::size_t>(i)];
        tracks.back()["loop"] = dumpLoop(vm.track(i));
        dumpKind(tracks.back(), vm.track(i));
        dumpLabel(tracks.back(), vm.track(i));
        mutes.push_back(vm.mixer().muted(i));
        solos.push_back(vm.mixer().soloed(i));
        levels.push_back(restingDb(eng, i));
        pans.push_back(vm.mixer().trackPan(i));
    }
    return textOf({
        {"name", name},
        {"setup", true},
        {"voices", vm.trackCount()},
        {"routing", static_cast<int>(vm.routing())},
        {"bpm", eng.clock().bpm()},
        {"song", dumpSong(eng.song())},
        {"mixer", {{"master", restingDb(eng, kMasterFader)}, {"levels", levels}, {"pans", pans}, {"mutes", mutes}, {"solos", solos}}},
        {"voice", tracks},
    });
}

bool applySetup(AudioEngine& eng, const std::string& jsonText, const Takes& takes) {
    const json j = json::parse(jsonText, nullptr, false);
    if (!j.is_object()) return false;
    if (!j.contains("voice") && !j.contains("voices") && !j.contains("name")) return false;
    applyJson(eng, j, takes);
    return true;
}

Takes collectTakes(AudioEngine& eng) {
    Takes out;
    for (int v = 0; v < kMaxTracks; ++v)
        for (int k = 0; k < kLoopSlots; ++k)
            if (const TakePtr take = eng.tracks().track(v).mic().on() ? eng.tracks().track(v).mic().takes().get(k) : nullptr) out[take->id()] = take;
    return out;
}

std::vector<TakeNote> takesIn(const std::string& jsonText) {
    std::vector<TakeNote> out;
    const auto add = [&](const json& loop) {
        const json& take = member(loop, "take");
        const json& id = member(take, "id");
        if (id.is_string()) out.push_back({id.get<std::string>(), number(member(take, "bpm"), 120.f)});
    };
    const auto addTrack = [&](const json& track) {
        const json& loop = member(track, "loop");
        add(loop);
        if (const json& others = member(loop, "others"); others.is_object())
            for (const json& other : others) add(other);
    };
    const json j = json::parse(jsonText, nullptr, false);
    addTrack(j);
    if (const json& tracks = member(j, "voice"); tracks.is_array())
        for (const json& track : tracks) addTrack(track);
    return out;
}

std::string dumpWholeTrack(AudioEngine& eng, int track, const std::string& presetName) {
    Track& v = eng.tracks().track(track);
    const FinalMixer& mix = eng.tracks().mixer();
    json j = dumpTrack(v);
    j["name"] = presetName;
    j["loop"] = dumpLoop(v);
    dumpKind(j, v);
    dumpLabel(j, v);
    j["level"] = restingDb(eng, track);
    j["pan"] = mix.trackPan(track);
    j["lane"] = dumpLane(eng.song().lane(track));
    if (const FaderKeys keys = eng.song().fader(track).keys(); !keys.empty()) j["fader"] = dumpKeys(keys);
    return textOf(j);
}

bool applyWholeTrack(AudioEngine& eng, int track, const std::string& jsonText, const Takes& takes) {
    const json j = json::parse(jsonText, nullptr, false);
    if (!j.is_object() || !j.contains("osc") || !j.contains("loop")) return false;
    Track& v = eng.tracks().track(track);
    FinalMixer& mix = eng.tracks().mixer();
    v.notes().setParam(NoteSettings::PNotes, 1.f);
    loadTrack(v, j);
    loadKind(v, j);
    loadLabel(v, j);
    loadLoop(v, member(j, "loop"), takes);
    mix.setTrackLevelDb(track, number(member(j, "level"), 0.f));
    mix.setTrackPan(track, number(member(j, "pan"), 0.f));
    mix.setMuted(track, false);
    mix.setSoloed(track, false);
    loadLane(eng.song().lane(track), member(j, "lane"));
    eng.song().fader(track).set(keysIn(member(j, "fader")));
    return true;
}

const char* presetMessage(PresetResult r) {
    switch (r) {
        case PresetResult::Ok: return "";
        case PresetResult::BadName: return "That name can't be used. Leave out / \\ : * ? \" < > | and a leading dot.";
        case PresetResult::NotFound: return "That file no longer exists.";
        case PresetResult::AlreadyExists: return "You already have one with that name.";
        case PresetResult::FactoryPreset: return "Built-in sounds can't be renamed or deleted. Use Save as.";
        case PresetResult::Unreadable: return "That file is damaged.";
        case PresetResult::WriteFailed: return "It couldn't be written. Is the disk full?";
    }
    return "";
}

bool validPresetName(const std::string& name) {
    if (name.empty() || name.size() > 100 || name.front() == '.' || name.front() == ' ' || name.back() == ' ' || !storableName(name))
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

// --- One track ---------------------------------------------------------------------------------

int PresetStore::index(int track) const {
    const PresetEntry* e = find(PresetKind::Sound, current(track));
    return e ? static_cast<int>(e - sounds_.data()) : 0;
}

PresetResult PresetStore::load(AudioEngine& eng, int track, const std::string& name, bool fresh) {
    const PresetEntry* e = find(PresetKind::Sound, name);
    if (!e) return PresetResult::NotFound;
    Track& v = eng.tracks().track(track);
    Slot& s = slot(track);
    const auto text = e->path.empty() ? std::optional<std::string>(R"({"name":"Init"})") : readTextFile(e->path);
    std::error_code ec;
    if (!text && !fs::exists(e->path, ec)) return PresetResult::NotFound;
    if (!text || !isPreset(json::parse(*text, nullptr, false))) return PresetResult::Unreadable;

    const json next = trackIn(*text), now = dumpNotes(v);
    const bool changed = !s.notes.empty() && textOf(now) != s.notes;
    const bool keep = !fresh && ((changed && (hasPattern(now) || hasArpeggio(now))) || (hasPattern(now) && !hasPattern(next)));
    const bool loses = keep ? soundEdited(eng, track) : edited(eng, track);
    const Snapshot replaced = loses ? Snapshot{s.name, dumpPreset(v)} : s.replaced;
    const std::string notes = s.notes;
    if (fresh) v.notes().setParam(NoteSettings::PNotes, 1.f);
    loadTrack(v, next, !keep);
    s = {name, dumpPreset(v), replaced, keep ? notes : textOf(dumpNotes(v)), keep, keep && (hasPattern(next) || hasArpeggio(next))};
    return PresetResult::Ok;
}

PresetResult PresetStore::loadNotes(AudioEngine& eng, int track) {
    const PresetEntry* e = find(PresetKind::Sound, current(track));
    if (!e) return PresetResult::NotFound;
    const auto text = e->path.empty() ? std::optional<std::string>("{}") : readTextFile(e->path);
    if (!text) return PresetResult::NotFound;
    Track& v = eng.tracks().track(track);
    Slot& s = slot(track);
    if (textOf(dumpNotes(v)) != s.notes) s.replaced = {s.name, dumpPreset(v)};
    const bool sound = soundEdited(eng, track);
    loadNotesOf(v, trackIn(*text));
    s.notes = textOf(dumpNotes(v));
    s.kept = s.otherNotes = false;
    if (!sound) s.clean = dumpPreset(v);
    return PresetResult::Ok;
}

PresetResult PresetStore::step(AudioEngine& eng, int track, int offset) {
    const int n = static_cast<int>(sounds_.size());
    int i = index(track);
    // Init suits every track, so this comes to an end.
    do i = ((i + offset) % n + n) % n;
    while (!suits(sounds_[static_cast<std::size_t>(i)], eng.tracks().track(track)));
    return load(eng, track, sounds_[static_cast<std::size_t>(i)].name);
}

PresetResult PresetStore::save(AudioEngine& eng, int track, const std::string& name, bool replace, int category) {
    if (!validPresetName(name)) return PresetResult::BadName;
    if (!replace && isOwn(PresetKind::Sound, name)) return PresetResult::AlreadyExists;
    if (category < 0) category = sounds_[static_cast<std::size_t>(index(track))].category;
    Track& v = eng.tracks().track(track);
    if (!writeTextFile(userPath(PresetKind::Sound, name), dumpPreset(v, name, category))) return PresetResult::WriteFailed;
    slot(track).name = name;
    slot(track).clean = dumpPreset(v);
    slot(track).notes = textOf(dumpNotes(v));
    slot(track).kept = slot(track).otherNotes = false;
    scan();
    return PresetResult::Ok;
}

bool PresetStore::edited(AudioEngine& eng, int track) const {
    return !slot(track).clean.empty() && dumpPreset(eng.tracks().track(track)) != slot(track).clean;
}

bool PresetStore::soundEdited(AudioEngine& eng, int track) const {
    return !slot(track).clean.empty() && soundIn(dumpPreset(eng.tracks().track(track))) != soundIn(slot(track).clean);
}

void PresetStore::recover(AudioEngine& eng, int track) {
    Slot& s = slot(track);
    if (s.replaced.name.empty()) return;
    Track& v = eng.tracks().track(track);
    const Snapshot back = s.replaced;
    const Snapshot now = edited(eng, track) ? Snapshot{s.name, dumpPreset(v)} : Snapshot{};
    applyPreset(v, back.text);
    s = {back.name, "changed", now, "changed"};  // no preset looks like "changed", so the sound counts as edited until it is saved
}

// --- All tracks --------------------------------------------------------------------------------

PresetStore::Everything PresetStore::everything(AudioEngine& eng) const { return {setup_, dumpSetup(eng), slots_, collectTakes(eng), saved_}; }

bool PresetStore::unsaved(AudioEngine& eng) const { return dumpSetup(eng) != saved_; }
void PresetStore::markSaved(AudioEngine& eng) { saved_ = dumpSetup(eng); }

/// Remember the tracks before they are replaced together. When nothing changed since the last time, what is
/// remembered already is worth more.
void PresetStore::keepTracks(AudioEngine& eng) {
    if (!cleanTracks_.empty() && dumpSetup(eng) != cleanTracks_) {
        before_ = everything(eng);
        ++replacements_;
    }
}

void PresetStore::tracksReplaced(AudioEngine& eng) {
    cleanTracks_ = saved_ = dumpSetup(eng);
    for (int i = 0; i < kMaxTracks; ++i) {
        slot(i).clean = dumpPreset(eng.tracks().track(i));
        slot(i).notes = textOf(dumpNotes(eng.tracks().track(i)));
    }
}

PresetResult PresetStore::loadSetup(AudioEngine& eng, const std::string& name) {
    const PresetEntry* e = find(PresetKind::Setup, name);
    if (!e) return PresetResult::NotFound;
    const auto text = readTextFile(e->path);
    if (!text || !json::parse(*text, nullptr, false).is_object()) return PresetResult::Unreadable;
    keepTracks(eng);
    if (!applySetup(eng, *text, loadTakes(takesFolder(e->path), takesIn(*text)))) return PresetResult::Unreadable;
    const TrackNames names = trackNamesIn(*text, name);
    slots_ = Slots{};
    for (int i = 0; i < kMaxTracks; ++i) slot(i).name = names[static_cast<std::size_t>(i)];
    setup_ = name;
    tracksReplaced(eng);
    eng.tracks().setSelected(0);
    return PresetResult::Ok;
}

PresetResult PresetStore::saveSetup(AudioEngine& eng, const std::string& name, bool replace) {
    if (!validPresetName(name)) return PresetResult::BadName;
    if (!replace && isOwn(PresetKind::Setup, name)) return PresetResult::AlreadyExists;
    const fs::path path = userPath(PresetKind::Setup, name), folder = takesFolder(path);
    const Takes takes = collectTakes(eng);
    if (!saveTakes(folder, takes) || !writeTextFile(path, dumpSetup(eng, name, names()))) return PresetResult::WriteFailed;
    dropOtherTakes(folder, takes);
    setup_ = name;
    cleanTracks_ = saved_ = dumpSetup(eng);
    scan();
    return PresetResult::Ok;
}

PresetResult PresetStore::loadSetupText(AudioEngine& eng, const std::string& text, const Takes& takes) {
    // Loading is generous with old and hand-made files. Here an empty result would replace somebody's work.
    if (const json tracks = member(json::parse(text, nullptr, false), "voice"); !tracks.is_array() || tracks.empty()) return PresetResult::Unreadable;
    Everything now = everything(eng);
    if (!applySetup(eng, text, takes)) return PresetResult::Unreadable;
    before_ = std::move(now);
    ++replacements_;
    const TrackNames given = trackNamesIn(text, kInit);
    slots_ = Slots{};
    for (int i = 0; i < kMaxTracks; ++i) slot(i).name = given[static_cast<std::size_t>(i)];
    setup_.clear();
    tracksReplaced(eng);
    eng.tracks().setSelected(0);
    return PresetResult::Ok;
}

bool PresetStore::importTrack(AudioEngine& eng, const std::string& text, const Takes& takes) {
    const int track = eng.tracks().trackCount();
    if (track >= kMaxTracks || !applyWholeTrack(eng, track, text, takes)) return false;
    const json name = member(json::parse(text, nullptr, false), "name");
    Slot s;
    s.name = name.is_string() ? name.get<std::string>() : kInit;
    s.clean = dumpPreset(eng.tracks().track(track));
    s.notes = textOf(dumpNotes(eng.tracks().track(track)));
    slot(track) = s;
    giveNewColor(eng.tracks(), track);
    eng.tracks().setTrackCount(track + 1);
    eng.tracks().setSelected(track);
    return true;
}

void PresetStore::addTrack(AudioEngine& eng, bool mic) {
    TrackManager& vm = eng.tracks();
    const int track = vm.trackCount();
    if (track >= kMaxTracks) return;
    Track& v = vm.track(track);
    if (v.mic().on() != mic) {
        for (int k = 0; k < kLoopSlots; ++k) v.looper().setLength(k, 1, 2);
        loadLoop(v, json::object(), {});
        eng.song().lane(track).set({});
        eng.song().fader(track).set({});
        v.mic().setOn(mic);
        v.label() = {};
        slot(track) = Slot{};
        load(eng, track, mic && find(PresetKind::Sound, kFirstMicPreset) ? kFirstMicPreset : kInit, true);
        // A phrase needs more than the two bars of a riff. In a song, one take can go from its beginning to its end.
        const int song = eng.song().on() ? eng.song().end(track) : 0;
        int bars = 3;
        while (mic && bars < kLoopBarCount - 1 && kLoopBars[bars] < song) ++bars;
        if (mic) v.looper().setParam(Looper::PBars, static_cast<float>(bars));
    }
    giveNewColor(vm, track);
    vm.setTrackCount(track + 1);
    vm.setSelected(track);
}

std::string PresetStore::shownName(AudioEngine& eng, int track) const {
    const std::string& own = eng.tracks().track(track).label().name;
    return own.find_first_not_of(' ') == std::string::npos ? current(track) : own;
}

TrackNames PresetStore::shownNames(AudioEngine& eng) const {
    TrackNames out;
    for (int v = 0; v < kMaxTracks; ++v) out[static_cast<std::size_t>(v)] = shownName(eng, v);
    return out;
}

TrackNames PresetStore::names() const {
    TrackNames out;
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = slots_[i].name;
    return out;
}

std::optional<std::string> PresetStore::ownText(const std::string& name) const {
    const PresetEntry* e = find(PresetKind::Sound, name);
    return e && e->own ? readTextFile(e->path) : std::nullopt;
}

PresetResult PresetStore::addOwn(const std::string& name, const std::string& text) {
    if (!validPresetName(name)) return PresetResult::BadName;
    if (find(PresetKind::Sound, name)) return PresetResult::AlreadyExists;
    const json j = json::parse(text, nullptr, false);
    if (!j.is_object() || !j.contains("voice")) return PresetResult::Unreadable;
    if (!writeTextFile(userPath(PresetKind::Sound, name), text)) return PresetResult::WriteFailed;
    scan();
    return PresetResult::Ok;
}

void PresetStore::clear(AudioEngine& eng) {
    keepTracks(eng);
    applyDefaults(eng);
    eng.tracks().setTrackCount(1);
    eng.tracks().setRouting(Routing::Selected);
    slots_ = Slots{};
    setup_.clear();
    eng.tracks().track(0).seq().setRecording(false);
    tracksReplaced(eng);
}

void PresetStore::removeTrack(AudioEngine& eng, int track) {
    TrackManager& vm = eng.tracks();
    FinalMixer& mix = vm.mixer();
    const int last = vm.trackCount() - 1;
    if (last < 1 || track < 0 || track > last) return;
    for (int i = 0; i < kMaxTracks; ++i) vm.track(i).seq().setRecording(false);  // keys must not fill another track
    struct Parts {
        json track, loop;
        bool mic, hears;
        Takes takes;
        float level, pan;
        bool muted, soloed;
        SongBlocks lane;
        FaderKeys fader;
        Slot slot;
        TrackLabel label;
    };
    const Takes all = collectTakes(eng);
    const auto take = [&](int i) {
        return Parts{dumpTrack(vm.track(i)), dumpLoop(vm.track(i)), vm.track(i).mic().on(), vm.track(i).mic().hears(), all, mix.trackLevelDb(i), mix.trackPan(i),
                     mix.muted(i), mix.soloed(i), eng.song().lane(i).blocks(), eng.song().fader(i).keys(), slot(i), vm.track(i).label()};
    };
    const auto put = [&](int i, const Parts& t) {
        loadTrack(vm.track(i), t.track);
        vm.track(i).mic().setOn(t.mic);
        vm.track(i).mic().setHears(t.hears && i < last);
        loadLoop(vm.track(i), t.loop, t.takes);
        mix.setTrackLevelDb(i, t.level);
        mix.setTrackPan(i, t.pan);
        mix.setMuted(i, t.muted);
        mix.setSoloed(i, t.soloed);
        eng.song().lane(i).set(t.lane);
        eng.song().fader(i).set(t.fader);
        slot(i) = t.slot;
        vm.track(i).label() = t.label;
    };
    // The tracks behind it move up. The removed one goes last, so adding a track brings it back.
    const Parts removed = take(track);
    const int selected = vm.selectedIndex();
    for (int i = track; i < last; ++i) put(i, take(i + 1));
    if (track < last) put(last, removed);
    vm.setTrackCount(last);
    vm.setSelected(selected > track ? selected - 1 : selected);
}

void PresetStore::restoreTracks(AudioEngine& eng) {
    if (!canRestoreTracks()) return;
    const Everything back = before_;
    before_ = everything(eng);
    ++replacements_;
    applySetup(eng, back.text, back.takes);
    slots_ = back.slots;
    setup_ = back.setup;
    cleanTracks_ = "changed";
    saved_ = back.saved;
}

// --- Files -------------------------------------------------------------------------------------

PresetResult PresetStore::loadNamed(AudioEngine& eng, const std::string& name) {
    if (!find(PresetKind::Sound, name)) return loadSetup(eng, name);
    const PresetResult r = load(eng, 0, name, true);
    markSaved(eng);  // nobody has done anything yet
    return r;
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
    const fs::path takes = takesFolder(e->path);
    fs::rename(e->path, target, ec);
    if (ec) return PresetResult::WriteFailed;
    if (kind == PresetKind::Setup && fs::exists(takes, ec)) fs::rename(takes, takesFolder(target), ec);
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
    const fs::path takes = takesFolder(e->path);
    fs::remove(e->path, ec);
    if (ec) return PresetResult::WriteFailed;
    if (kind == PresetKind::Setup) dropOtherTakes(takes, {});
    scan();
    if (kind == PresetKind::Setup && setup_ == name && !find(kind, name)) setup_.clear();
    return PresetResult::Ok;
}

}  // namespace synth
