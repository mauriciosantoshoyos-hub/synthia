// SPDX-License-Identifier: GPL-3.0-or-later
// Renders a note, or a preset's own sequence, to a WAV file. Needs no sound card.
#include "core/files.h"
#include "engine/audio_engine.h"
#include "engine/wav_writer.h"
#include "presets/preset_store.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {

constexpr const char* kUsage =
    "synth-render [--preset NAME] [--note 0-127 | --no-note] [--velocity 1-127] [--ms 800]\n"
    "             [--wave sine|saw|square] [--rate 48000] [--out note.wav]\n"
    "The key is released after three quarters of the time.\n";

struct Options {
    std::string preset;
    std::optional<int> note = 60;
    int velocity = 100;
    int ms = 800;
    std::optional<int> wave;
    int rate = 48000;
    std::string out = "note.wav";
};

std::optional<int> parseInt(const std::string& s, int lo, int hi) {
    char* end = nullptr;
    errno = 0;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (s.empty() || *end != '\0' || errno != 0 || v < lo || v > hi) return std::nullopt;
    return static_cast<int>(v);
}

std::optional<int> parseWave(const std::string& s) {
    if (s == "sine") return synth::Oscillator::Sine;
    if (s == "saw") return synth::Oscillator::Saw;
    if (s == "square") return synth::Oscillator::Square;
    return std::nullopt;
}

/// Return the options, or nothing (after naming the bad argument in `problem`).
std::optional<Options> parseArguments(const std::vector<std::string>& args, std::string& problem) {
    Options o;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--no-note") {
            o.note = std::nullopt;
            continue;
        }
        problem = a;
        if (i + 1 >= args.size()) return std::nullopt;
        const std::string& value = args[++i];
        std::optional<int> n = 0;
        if (a == "--preset") o.preset = value;
        else if (a == "--out") o.out = value;
        else if (a == "--note") o.note = n = parseInt(value, 0, 127);
        else if (a == "--velocity") o.velocity = (n = parseInt(value, 1, 127)).value_or(0);
        else if (a == "--ms") o.ms = (n = parseInt(value, 1, 600000)).value_or(0);
        else if (a == "--rate") o.rate = (n = parseInt(value, 8000, 192000)).value_or(0);
        else if (a == "--wave") o.wave = n = parseWave(value);
        else return std::nullopt;
        if (!n) return std::nullopt;
    }
    return o;
}

}  // namespace

int main(int argc, char** argv) {
    const std::vector<std::string> args(argv + 1, argv + argc);
    if (std::find(args.begin(), args.end(), "--help") != args.end()) {
        std::fputs(kUsage, stdout);
        return 0;
    }
    std::string problem;
    const auto options = parseArguments(args, problem);
    if (!options) {
        std::fprintf(stderr, "bad or incomplete argument: %s\n%s", problem.c_str(), kUsage);
        return 2;
    }

    const auto engine = std::make_unique<synth::AudioEngine>();
    engine->prepare(static_cast<float>(options->rate), 256);
    if (!options->preset.empty()) {
        synth::PresetStore store(synth::factoryPresetDir(), synth::userPresetDir());
        const synth::PresetResult r = store.loadNamed(*engine, options->preset);
        if (r != synth::PresetResult::Ok) {
            std::fprintf(stderr, "%s: %s\n", options->preset.c_str(), synth::presetMessage(r));
            return 1;
        }
    }
    if (options->wave)
        engine->voices().voice(0).osc().setParam(synth::Oscillator::PWave, static_cast<float>(*options->wave));

    const int frames = std::max<int>(1, static_cast<int>(static_cast<long long>(options->ms) * options->rate / 1000));
    std::vector<float> stereo(static_cast<std::size_t>(frames) * 2);
    std::vector<synth::MidiEvent> events;
    if (options->note) {
        events = {synth::noteOnEvent(0, *options->note, options->velocity), synth::noteOffEvent(0, *options->note)};
        events[1].sampleOffset = frames * 3 / 4;
    }
    engine->process(stereo.data(), frames, events.data(), static_cast<int>(events.size()));
    if (!synth::writeWav(options->out, stereo.data(), frames, 2, options->rate)) {
        std::fprintf(stderr, "could not write %s\n", options->out.c_str());
        return 1;
    }
    std::printf("wrote %s (%d ms)\n", options->out.c_str(), options->ms);
    return 0;
}
