// SPDX-License-Identifier: GPL-3.0-or-later
#include "mic/take_file.h"

#include "tape/wav_file.h"

#include <algorithm>
#include <cctype>

namespace synth {
namespace fs = std::filesystem;
namespace {

constexpr int kPart = 65536;

fs::path fileOf(const fs::path& folder, const std::string& id) { return folder / (id + ".wav"); }

bool saveTake(const fs::path& path, const Take& take) {
    const fs::path part = fs::path(path).concat(".part");
    std::error_code ec;
    fs::remove(part, ec);
    auto wav = WavWriter::create(part, static_cast<int>(take.rate()), 32, 1);
    bool ok = wav.has_value();
    std::vector<float> samples;
    // The whole length, so that it lines up in other programs too.
    for (int at = 0; ok && at < take.frames(); at += kPart) {
        samples.resize(static_cast<std::size_t>(std::min(kPart, take.frames() - at)));
        for (std::size_t i = 0; i < samples.size(); ++i) samples[i] = take.at(at + static_cast<int>(i));
        ok = wav->write(samples);
    }
    ok = ok && wav->close();
    wav.reset();
    if (ok) fs::rename(part, path, ec);
    if (ok && !ec) return true;
    fs::remove(part, ec);
    return false;
}

TakePtr loadTake(const fs::path& path, const TakeNote& note) {
    auto wav = WavReader::open(path);
    // Half an hour at 48 kHz. No loop is longer, and a broken header mustn't ask for all the memory there is.
    constexpr uint64_t kMost = 1800ull * 48000;
    if (!wav || wav->frames() == 0 || wav->frames() > kMost) return nullptr;
    auto take = std::make_shared<Take>(note.id, static_cast<int>(wav->frames()), static_cast<float>(wav->sampleRate()), note.bpm);
    std::vector<float> stereo(2 * static_cast<std::size_t>(kPart));
    for (int at = 0; at < take->frames();) {
        const int got = static_cast<int>(wav->read(stereo));
        if (got == 0) break;
        for (int i = 0; i < got && at < take->frames(); ++i, ++at) take->put(at, stereo[2 * static_cast<std::size_t>(i)]);
    }
    return take;
}

}  // namespace

bool validTakeId(const std::string& id) {
    return !id.empty() && id.size() < 100 && std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isalnum(c) || c == '-'; });
}

bool saveTakes(const fs::path& folder, const Takes& takes) {
    std::error_code ec;
    if (!takes.empty()) fs::create_directories(folder, ec);
    return std::all_of(takes.begin(), takes.end(), [&](const auto& entry) {
        const auto& [id, take] = entry;
        if (!validTakeId(id) || !take) return false;
        const fs::path path = fileOf(folder, id);
        return (fs::exists(path, ec) && !take->open()) || saveTake(path, *take);
    });
}

Takes loadTakes(const fs::path& folder, const std::vector<TakeNote>& wanted) {
    Takes out;
    for (const TakeNote& note : wanted)
        if (validTakeId(note.id) && !out.count(note.id))
            if (TakePtr take = loadTake(fileOf(folder, note.id), note)) out[note.id] = std::move(take);
    return out;
}

}  // namespace synth
