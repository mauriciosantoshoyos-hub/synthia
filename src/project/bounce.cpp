// SPDX-License-Identifier: GPL-3.0-or-later
#include "project/bounce.h"

#include "core/files.h"

#include "notes/rates.h"
#include "presets/preset_store.h"
#include "tape/midi_file.h"
#include "tape/wav_file.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <span>

namespace synth {
namespace fs = std::filesystem;
namespace {

constexpr int kStep = 256;

bool any(const TrackSet& set) { return std::find(set.begin(), set.end(), true) != set.end(); }

int patternBars(const Sequencer& seq) {
    return std::max(1, static_cast<int>(std::ceil(seq.length() * kStepRateBeats[seq.choice(Sequencer::PRate)] / 4.0 - 1.0e-9)));
}

/// How long everything takes that a pass switches on.
int longestRound(AudioEngine& eng, const BouncePass& p) {
    int bars = 1;
    for (std::size_t v = 0; v < p.loops.size(); ++v) {
        Track& t = eng.tracks().track(static_cast<int>(v));
        if (p.loops[v]) bars = std::max(bars, static_cast<int>(std::lround(t.looper().beats() / 4.0)));
        if (p.patterns[v]) bars = std::max(bars, patternBars(t.seq()));
    }
    return bars;
}

/// The files of one source while they are being written.
struct Output {
    fs::path base;
    std::string title;
    std::optional<WavWriter> wav;
    std::vector<TimedMidi> notes;
    bool midi = false;

    fs::path part(const char* ending) const { return fs::path(base).concat(ending).concat(".part"); }
};

bool writeBytes(const fs::path& path, const std::vector<uint8_t>& bytes) {
    File f(openFile(path, "wb"));
    if (!f) return false;
    const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f.get()) == bytes.size();
    return std::fclose(f.release()) == 0 && ok;
}

/// Give a finished file its name.
bool keep(const Output& o, const char* ending) {
    std::error_code ec;
    fs::rename(o.part(ending), fs::path(o.base).concat(ending), ec);
    return !ec;
}

void prepareEngine(AudioEngine& e, const BouncePass& p) {
    e.song().setOn(p.song);
    e.song().setRepeats(false);
    e.song().setStartBar(0);
    for (int v = 0; v < kMaxTracks; ++v) {
        Track& t = e.tracks().track(v);
        t.looper().setParam(Looper::POn, p.loops[static_cast<std::size_t>(v)] ? 1.f : 0.f);
        t.seq().setParam(Sequencer::POn, p.patterns[static_cast<std::size_t>(v)] ? 1.f : 0.f);
    }
}

/// Renders one pass.
class Run {
public:
    Run(const std::string& setup, const Takes& takes, float rate, const BouncePass& pass, const BounceFiles& files)
        : engine_(std::make_unique<AudioEngine>()), pass_(pass), files_(files), rate_(rate) {
        engine_->tracks().limitWorkers(0);  // the user's own music needs the other cores
        engine_->prepare(rate, kStep);
        applySetup(*engine_, setup, takes);
        prepareEngine(*engine_, pass);
    }
    ~Run() {
        std::error_code ec;
        for (Output& o : outputs_) {
            o.wav.reset();  // Windows deletes only closed files
            for (const char* ending : {".wav", ".mid"}) fs::remove(o.part(ending), ec);  // what wasn't finished
        }
    }
    Run(const Run&) = delete;
    Run& operator=(const Run&) = delete;

    template <typename Fn>  // Fn(share of the pass that is done) -> whether to go on
    BounceResult go(Fn tell) {
        if (!open()) return BounceResult::WriteFailed;
        AudioEngine& e = *engine_;
        for (int i = 0; i < 40; ++i) e.process(out_.data(), kStep, nullptr, 0);  // let every setting arrive
        const uint64_t frames = static_cast<uint64_t>(std::llround(pass_.bars * 240.0 / static_cast<double>(e.clock().bpm()) * static_cast<double>(rate_)));
        e.clock().playFrom(0.0);
        // The song ends itself, perhaps in the middle of a block, and only the last piece of a block can be saved.
        // So the last samples come one by one.
        while (at_ < frames) {
            const uint64_t left = frames - at_;
            if (!step(left > kStep + 4 ? kStep : left > 4 ? static_cast<int>(left - 4) : 1)) return BounceResult::WriteFailed;
            if (!tell(0.97f * static_cast<float>(at_) / static_cast<float>(frames))) return BounceResult::Cancelled;
        }
        e.clock().setPlaying(false);
        for (int v = 0; v < kMaxTracks; ++v) e.tracks().track(v).arp().setParam(Arpeggiator::PHold, 0.f);
        // Then the last echoes.
        const uint64_t quietEnough = static_cast<uint64_t>(0.3f * rate_), longest = static_cast<uint64_t>(20.f * rate_);
        for (uint64_t quiet = 0; files_.sound && quiet < quietEnough && at_ < frames + longest;) {
            if (!step(kStep)) return BounceResult::WriteFailed;
            quiet = loudest_ < 3.0e-4f ? quiet + kStep : 0;
            if (!tell(0.97f)) return BounceResult::Cancelled;
        }
        return finish(frames) ? BounceResult::Ok : BounceResult::WriteFailed;
    }

    const TrackSet& clipped() const { return clipped_; }

private:
    static constexpr std::size_t kMix = kMaxTracks;

    bool wants(std::size_t source) const { return source == kMix ? pass_.mix : pass_.tracks[source]; }

    bool open() {
        std::error_code ec;
        for (std::size_t i = 0; i <= kMix; ++i) {
            if (!wants(i)) continue;
            Output& o = outputs_[i];
            o.base = i == kMix ? files_.mix : files_.tracks[i];
            fs::create_directories(o.base.parent_path(), ec);
            o.midi = i != kMix && !engine_->tracks().track(static_cast<int>(i)).mic().on();
            if (o.midi) {
                o.title = files_.titles[i];
                o.notes.push_back({0, 0, 0, 0, engine_->clock().bpm()});
            }
            if (!files_.sound) continue;
            fs::remove(o.part(".wav"), ec);
            o.wav = WavWriter::create(o.part(".wav"), static_cast<int>(rate_), files_.bits);
            if (!o.wav) return false;
        }
        return true;
    }

    bool step(int frames) {
        engine_->process(out_.data(), frames, nullptr, 0);
        const std::size_t samples = 2 * static_cast<std::size_t>(frames);
        const TrackManager& tracks = engine_->tracks();
        loudest_ = 0.f;
        for (std::size_t i = 0; i <= kMix; ++i) {
            if (!wants(i)) continue;
            Output& o = outputs_[i];
            const float* sound = out_.data();
            if (i != kMix) {
                const int v = static_cast<int>(i);
                for (std::size_t n = 0; n < samples / 2; ++n) {
                    track_[2 * n] = tracks.left(v)[n];
                    track_[2 * n + 1] = tracks.right(v)[n];
                }
                sound = track_.data();
                for (const MidiEvent& e : engine_->tracks().track(v).played())
                    o.notes.push_back({at_ + static_cast<uint64_t>(e.sampleOffset), e.status, e.data1, e.data2, 0.f});
            }
            float peak = 0.f;
            for (std::size_t n = 0; n < samples; ++n) peak = std::max(peak, std::fabs(sound[n]));
            loudest_ = std::max(loudest_, peak);
            // The mix has a limiter. A track can be louder than this before its fader.
            if (i != kMix && o.wav && files_.bits < 32 && peak > 1.f) clipped_[i] = true;
            if (o.wav && !o.wav->write({sound, samples})) return false;
        }
        at_ += static_cast<uint64_t>(frames);
        return true;
    }

    bool finish(uint64_t frames) {
        for (std::size_t i = 0; i <= kMix; ++i) {
            if (!wants(i)) continue;
            Output& o = outputs_[i];
            if (o.wav && !(o.wav->close() && keep(o, ".wav"))) return false;
            if (!o.midi) continue;
            // What ends with the music ends at its last sample, not a moment after it.
            for (TimedMidi& m : o.notes) m.frame = std::min(m.frame, frames);
            if (!writeBytes(o.part(".mid"), midiFile(o.notes, frames, static_cast<double>(rate_), o.title)) || !keep(o, ".mid")) return false;
        }
        return true;
    }

    std::unique_ptr<AudioEngine> engine_;
    BouncePass pass_;
    const BounceFiles& files_;
    float rate_;
    std::array<Output, kMaxTracks + 1> outputs_{};
    std::array<float, 2 * kStep> out_{}, track_{};
    uint64_t at_ = 0;
    float loudest_ = 0.f;
    TrackSet clipped_{};
};

}  // namespace

std::vector<BouncePass> bouncePasses(AudioEngine& eng, const TrackSet& wanted, bool mix) {
    const int count = eng.tracks().trackCount();
    TrackSet hasLoop{}, hasPattern{};
    for (int v = 0; v < count; ++v) {
        hasLoop[static_cast<std::size_t>(v)] = eng.tracks().track(v).loopFilled(eng.tracks().track(v).looper().slot());
        hasPattern[static_cast<std::size_t>(v)] = !eng.tracks().track(v).mic().on() && eng.tracks().track(v).seq().usedSteps() > 0;
    }

    std::vector<BouncePass> out;
    BouncePass main;
    main.mix = mix;
    TrackSet heard{};
    if (const int bars = eng.song().end(count); bars > 0) {
        main.song = true;
        main.bars = bars;
        for (int v = 0; v < count; ++v) heard[static_cast<std::size_t>(v)] = eng.song().lane(v).end() > 0;
    } else {
        for (std::size_t v = 0; v < heard.size(); ++v) {
            main.loops[v] = hasLoop[v] && eng.tracks().track(static_cast<int>(v)).looper().on();
            main.patterns[v] = hasPattern[v] && eng.tracks().track(static_cast<int>(v)).seq().on();
            heard[v] = main.loops[v] || main.patterns[v];
        }
        // With nothing switched on, there would be nothing to hear. Then everything plays.
        if (!any(heard)) {
            main.loops = hasLoop;
            for (std::size_t v = 0; v < heard.size(); ++v) {
                main.patterns[v] = hasPattern[v] && !hasLoop[v];
                heard[v] = main.loops[v] || main.patterns[v];
            }
        }
    }
    if (any(heard)) {
        for (std::size_t v = 0; v < heard.size(); ++v) main.tracks[v] = wanted[v] && heard[v];
        if (!main.song) main.bars = longestRound(eng, main);
        if (main.mix || any(main.tracks)) out.push_back(main);
    }

    BouncePass rest;
    for (std::size_t v = 0; v < heard.size(); ++v) {
        if (!wanted[v] || heard[v]) continue;
        rest.loops[v] = hasLoop[v];
        rest.patterns[v] = hasPattern[v] && !hasLoop[v];
        rest.tracks[v] = rest.loops[v] || rest.patterns[v];
    }
    rest.bars = longestRound(eng, rest);
    if (any(rest.tracks)) out.push_back(rest);
    return out;
}

double bounceBytes(const std::vector<BouncePass>& passes, double bpm, double sampleRate, int bits) {
    double bytes = 0.0;
    for (const BouncePass& p : passes) {
        const double files = static_cast<double>(std::count(p.tracks.begin(), p.tracks.end(), true)) + (p.mix ? 1.0 : 0.0);
        bytes += files * p.bars * 240.0 / std::max(1.0, bpm) * sampleRate * 2.0 * bits / 8.0;
    }
    return bytes;
}

BounceReport bounce(const std::string& setup, const Takes& takes, float sampleRate, const std::vector<BouncePass>& passes, const BounceFiles& files,
                    std::atomic<float>& progress, const std::atomic<bool>& cancel) {
    BounceReport report;
    int all = 0, done = 0;
    for (const BouncePass& p : passes) all += p.bars;
    for (const BouncePass& p : passes) {
        const auto run = std::make_unique<Run>(setup, takes, sampleRate, p, files);
        report.result = run->go([&](float share) {
            progress = (static_cast<float>(done) + share * static_cast<float>(p.bars)) / static_cast<float>(all);
            return !cancel;
        });
        for (std::size_t v = 0; v < report.clipped.size(); ++v) report.clipped[v] = report.clipped[v] || run->clipped()[v];
        if (report.result != BounceResult::Ok) return report;
        done += p.bars;
    }
    progress = 1.f;
    return report;
}

}  // namespace synth
