// SPDX-License-Identifier: GPL-3.0-or-later
#include "project/project.h"

#include "core/files.h"
#include "core/threads.h"
#include "nlohmann/json.hpp"
#include "tape/recorder.h"

#include <algorithm>
#include <utility>

namespace synth {
namespace fs = std::filesystem;
namespace {
using json = nlohmann::json;

constexpr const char* kProjectFile = "project.json";
constexpr const char* kSettingsFile = "settings.json";
constexpr const char* kMapFolder = "maps";
constexpr const char* kTakeFolder = "takes";
constexpr int kVersion = 1;

json parse(const std::string& text) { return json::parse(text, nullptr, false); }
std::string textOf(const json& j) { return j.dump(1, ' ', false, json::error_handler_t::replace); }

bool isKind(const json& j, const char* kind) {
    if (!j.is_object()) return false;
    const auto it = j.find("synthia");
    return it != j.end() && it->is_string() && it->get_ref<const std::string&>() == kind;
}

/// Texts that are JSON themselves become part of the file, so that people can read it.
json dumpTexts(const NamedTexts& texts) {
    json out = json::object();
    for (const auto& [name, text] : texts)
        if (json one = parse(text); one.is_object()) out[name] = std::move(one);
    return out;
}
NamedTexts readTexts(const json& j, const char* key) {
    NamedTexts out;
    const auto it = j.find(key);
    if (it == j.end() || !it->is_object()) return out;
    for (const auto& [name, one] : it->items())
        if (one.is_object()) out[name] = textOf(one);
    return out;
}
std::string readText(const json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string{};
}

/// The first file in a folder that is an exported track.
std::optional<fs::path> trackFileIn(const fs::path& folder) {
    std::error_code ec;
    std::vector<fs::path> files;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == ".json") files.push_back(it->path());
    std::sort(files.begin(), files.end());
    for (const fs::path& f : files)
        if (isKind(parse(readTextFile(f).value_or("")), "track")) return f;
    return std::nullopt;
}

/// List the folders in `parent` that `fits`, newest first, going by the time in their names.
template <typename Fn>
std::vector<ExportEntry> listFolders(const fs::path& parent, Fn fits) {
    std::vector<ExportEntry> out;
    std::error_code ec;
    for (fs::directory_iterator it(parent, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ignored;
        if (it->is_directory(ignored) && fits(it->path())) out.push_back({it->path().filename().string(), it->path()});
    }
    std::sort(out.begin(), out.end(), [](const ExportEntry& a, const ExportEntry& b) { return a.name > b.name; });
    return out;
}

void addPresets(PresetStore& presets, const NamedTexts& texts) {
    for (const auto& [name, text] : texts) presets.addOwn(name, text);  // the user's own version wins
}

}  // namespace

std::string dumpProject(const Project& p) {
    return textOf({{"synthia", "project"}, {"version", kVersion}, {"name", p.name}, {"selected", p.selected}, {"presets", dumpTexts(p.presets)}, {"setup", parse(p.setup)}});
}

std::optional<Project> parseProject(const std::string& jsonText) {
    const json j = parse(jsonText);
    if (!isKind(j, "project")) return std::nullopt;
    const auto setup = j.find("setup"), selected = j.find("selected");
    if (setup == j.end() || !setup->is_object()) return std::nullopt;
    const bool number = selected != j.end() && selected->is_number_integer();
    return Project{readText(j, "name"), textOf(*setup), number ? std::clamp(selected->get<int>(), 0, kMaxTracks - 1) : 0, readTexts(j, "presets")};
}

std::string dumpTrackFile(const TrackFile& t) {
    return textOf({{"synthia", "track"}, {"version", kVersion}, {"presets", dumpTexts(t.presets)}, {"track", parse(t.track)}});
}

std::optional<TrackFile> parseTrackFile(const std::string& jsonText) {
    const json j = parse(jsonText);
    if (!isKind(j, "track")) return std::nullopt;
    const auto track = j.find("track");
    if (track == j.end() || !track->is_object()) return std::nullopt;
    return TrackFile{textOf(*track), readTexts(j, "presets")};
}

Project currentProject(AudioEngine& eng, const PresetStore& presets, const std::string& name) {
    Project p{name, dumpSetup(eng, name, presets.names()), eng.tracks().selectedIndex(), {}};
    for (int v = 0; v < eng.tracks().trackCount(); ++v)
        if (auto text = presets.ownText(presets.current(v))) p.presets[presets.current(v)] = std::move(*text);
    return p;
}

TrackFile currentTrack(AudioEngine& eng, const PresetStore& presets, int track) {
    const std::string& name = presets.current(track);
    TrackFile t{dumpWholeTrack(eng, track, name), {}};
    if (auto text = presets.ownText(name)) t.presets[name] = std::move(*text);
    return t;
}

bool openProject(AudioEngine& eng, PresetStore& presets, const Project& p, const Takes& takes) {
    eng.clock().setPlaying(false);
    if (presets.loadSetupText(eng, p.setup, takes) != PresetResult::Ok) return false;
    addPresets(presets, p.presets);
    eng.tracks().setSelected(std::min(p.selected, eng.tracks().trackCount() - 1));
    return true;
}

bool openTrack(AudioEngine& eng, PresetStore& presets, const TrackFile& t, const Takes& takes) {
    if (!presets.importTrack(eng, t.track, takes)) return false;
    addPresets(presets, t.presets);
    return true;
}

std::optional<fs::path> projectFolder(const fs::path& path) {
    std::error_code ec;
    const fs::path folder = fs::is_directory(path, ec) ? path : path.parent_path();
    return !path.empty() && fs::is_regular_file(folder / kProjectFile, ec) ? std::optional(folder) : std::nullopt;
}

std::optional<fs::path> trackFile(const fs::path& path) {
    std::error_code ec;
    if (fs::is_directory(path, ec)) return trackFileIn(path);
    const bool is = fs::is_regular_file(path, ec) && isKind(parse(readTextFile(path).value_or("")), "track");
    return is ? std::optional(path) : std::nullopt;
}

std::vector<ExportEntry> listProjects(const fs::path& folder) {
    return listFolders(folder, [](const fs::path& p) { return projectFolder(p).has_value(); });
}
std::vector<ExportEntry> listTracks(const fs::path& folder) {
    return listFolders(folder, [](const fs::path& p) { return trackFileIn(p).has_value(); });
}

fs::path newExportFolder(const fs::path& parent, int64_t seconds, const std::string& name) {
    const std::string base = recordingName(seconds, name);
    std::error_code ec;
    fs::path out = parent / base;
    for (int k = 2; fs::exists(out, ec) && k < 1000; ++k) out = parent / (base + "-" + std::to_string(k));
    return out;
}

namespace {
/// The number of a track for the name of a file. With more than nine, all have two digits, so that they are listed in order.
std::string fileNumber(int track, int count) { return (count > 9 && track < 9 ? "0" : "") + std::to_string(track + 1); }
}  // namespace

ExportPlan planProject(AudioEngine& eng, const PresetStore& presets, const fs::path& folder, bool sound, int bits) {
    TrackSet all{};
    std::fill_n(all.begin(), eng.tracks().trackCount(), true);
    ExportPlan p{folder, dumpSetup(eng), collectTakes(eng), eng.sampleRate(), bouncePasses(eng, all, sound), {{}, presets.shownNames(eng), folder / "mix", sound, bits}};
    for (int v = 0; v < kMaxTracks; ++v)
        p.files.tracks[static_cast<std::size_t>(v)] = folder / "tracks" / (fileNumber(v, eng.tracks().trackCount()) + "-" + plainName(presets.shownName(eng, v)));
    return p;
}

ExportPlan planTrack(AudioEngine& eng, const PresetStore& presets, int track, const fs::path& folder, bool sound, int bits) {
    TrackSet one{};
    one[static_cast<std::size_t>(track)] = true;
    ExportPlan p{folder, dumpSetup(eng), collectTakes(eng), eng.sampleRate(), bouncePasses(eng, one, false), {{}, presets.shownNames(eng), {}, sound, bits}};
    p.files.tracks[static_cast<std::size_t>(track)] = folder / folder.filename();
    return p;
}

Takes readTakes(const fs::path& path, const std::string& text) {
    std::error_code ec;
    const fs::path folder = fs::is_directory(path, ec) ? path : path.parent_path();
    // A project keeps the takes of all its tracks beside the folder with the tracks.
    for (const fs::path& place : {folder / kTakeFolder, folder.parent_path() / kTakeFolder})
        if (fs::is_directory(place, ec)) return loadTakes(place, takesIn(text));
    return {};
}

namespace {
bool writeTrackFile(AudioEngine& eng, const PresetStore& presets, int track, const ExportPlan& plan) {
    return writeTextFile(fs::path(plan.files.tracks[static_cast<std::size_t>(track)]).concat(".json"), dumpTrackFile(currentTrack(eng, presets, track)));
}
}  // namespace

bool writeTrack(AudioEngine& eng, const PresetStore& presets, int track, const ExportPlan& plan) {
    Takes own;
    for (const TakeNote& note : takesIn(dumpWholeTrack(eng, track, "")))
        if (const auto it = plan.takes.find(note.id); it != plan.takes.end()) own.insert(*it);
    return writeTrackFile(eng, presets, track, plan) && saveTakes(plan.folder / kTakeFolder, own);
}

bool writeProject(AudioEngine& eng, const PresetStore& presets, const std::string& name, const ExportPlan& plan, const std::string& settings,
                  const NamedTexts& maps) {
    bool ok = writeTextFile(plan.folder / kProjectFile, dumpProject(currentProject(eng, presets, name))) &&
              writeTextFile(plan.folder / kSettingsFile, settings);
    for (int v = 0; ok && v < eng.tracks().trackCount(); ++v) ok = writeTrackFile(eng, presets, v, plan);
    for (const auto& [map, text] : maps) ok = ok && writeTextFile(plan.folder / kMapFolder / (plainName(map) + ".json"), text);
    return ok && saveTakes(plan.folder / kTakeFolder, plan.takes);
}

std::optional<Project> readProject(const fs::path& folder) { return parseProject(readTextFile(folder / kProjectFile).value_or("")); }

ProjectExtras readExtras(const fs::path& folder) {
    ProjectExtras out{readTextFile(folder / kSettingsFile), {}};
    std::error_code ec;
    for (fs::directory_iterator it(folder / kMapFolder, ec), end; !ec && it != end; it.increment(ec))
        if (auto text = it->path().extension() == ".json" ? readTextFile(it->path()) : std::nullopt) out.maps.push_back(std::move(*text));
    return out;
}

ExportJob::ExportJob(ExportPlan plan) : plan_(std::move(plan)), thread_([this] {
    lowerThreadPriority();  // the music that is playing goes first
    result_ = bounce(plan_.setup, plan_.takes, plan_.sampleRate, plan_.passes, plan_.files, progress_, cancel_);
    done_.store(true, std::memory_order_release);
}) {}

ExportJob::~ExportJob() {
    cancel_ = true;
    thread_.join();
}

}  // namespace synth
