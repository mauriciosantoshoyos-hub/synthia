// SPDX-License-Identifier: GPL-3.0-or-later
#include "tape/recorder.h"

#include "core/files.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <future>

namespace synth {
namespace fs = std::filesystem;
namespace {

constexpr std::size_t kPeakFrames = 1024;

/// Keep letters, digits and a few signs. Everything else in a file name causes trouble somewhere.
std::string plainName(const std::string& text) {
    std::string out;
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        const bool fine = c >= 0x80 || std::isalnum(c) || ch == '_' || ch == '.';
        if (fine) out += ch;
        else if (!out.empty() && out.back() != '-') out += '-';
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out;
}

/// Report whether a name begins like the ones we give, such as "2026-12-24T081500-mix".
bool isRecordingName(const std::string& name) {
    constexpr const char* kShape = "dddd-dd-ddTdddddd-";
    for (std::size_t i = 0; kShape[i]; ++i) {
        if (i >= name.size()) return false;
        const bool digit = name[i] >= '0' && name[i] <= '9';
        if (kShape[i] == 'd' ? !digit : name[i] != kShape[i]) return false;
    }
    return true;
}

bool writeBytes(const fs::path& path, const std::vector<uint8_t>& bytes) {
    File f(std::fopen(path.c_str(), "wbx"));
    if (!f) return false;
    const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f.get()) == bytes.size();
    return std::fclose(f.release()) == 0 && ok;
}

}  // namespace

RecordFormat sanitized(RecordFormat f) {
    if (f.bits != 16 && f.bits != 32) f.bits = 24;
    return f;
}

fs::path recordFolder(const RecordFormat& f) {
    if (f.folder.empty()) return userRecordingDir();
    if (f.folder == "~" || f.folder.compare(0, 2, "~/") == 0) return homeDir() / f.folder.substr(std::min<std::size_t>(2, f.folder.size()));
    const fs::path p(f.folder);
    return p.is_absolute() ? p : homeDir() / p;
}

std::string recordingName(int64_t seconds, const std::string& what) {
    const std::time_t t = static_cast<std::time_t>(seconds);
    std::tm local{};
    localtime_r(&t, &local);
    char stamp[32]{};
    std::strftime(stamp, sizeof stamp, "%Y-%m-%dT%H%M%S", &local);
    const std::string name = plainName(what);
    return std::string(stamp) + "-" + (name.empty() ? "recording" : name);
}

std::vector<Recording> listRecordings(const fs::path& folder, const char* extension) {
    std::vector<Recording> out;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().stem().string();
        if (it->path().extension() == extension && isRecordingName(name)) out.push_back({name, it->path()});
    }
    std::sort(out.begin(), out.end(), [](const Recording& a, const Recording& b) { return a.name > b.name; });
    return out;
}

Recorder::Recorder() : thread_([this] { run(); }) {}

Recorder::~Recorder() {
    prepare(rate_);  // end what is being recorded; the audio thread has stopped by now
    {
        const std::lock_guard lock(mutex_);
        quit_ = true;
    }
    wake_.notify_one();
    thread_.join();
}

// --- The panel's side --------------------------------------------------------------------------

void Recorder::setMixFormat(const RecordFormat& f) {
    const std::lock_guard lock(mutex_);
    Source& s = sources_[kMix];
    s.format = sanitized(f);
    s.format.wav = true;  // the mix is always the finished sound
    s.format.midi = false;
}

void Recorder::setVoiceFormat(int voice, const RecordFormat& f, const std::string& name) {
    if (voice < 0 || voice >= kMaxVoices) return;
    const std::size_t v = static_cast<std::size_t>(voice);
    {
        const std::lock_guard lock(mutex_);
        sources_[v] = {sanitized(f), name};
    }
    if ((f.wav || f.midi) && !channels_[v].load()) {
        owned_[v] = std::make_unique<Channel>();
        channels_[v] = owned_[v].get();
    }
    voiceWav_[v] = f.wav;
    voiceMidi_[v] = f.midi;
}

void Recorder::recordMix(bool on) {
    if (on) {
        const std::lock_guard lock(mutex_);  // a controller may ask at the same moment as the panel
        playing_ = false;
        playAfterRecording_ = false;
        if (!channels_[kMix].load()) {
            owned_[kMix] = std::make_unique<Channel>();
            channels_[kMix] = owned_[kMix].get();
        }
    }
    mixWanted_ = on;
}

double Recorder::mixSeconds() const {
    const Channel* c = channels_[kMix].load();
    return c ? static_cast<double>(c->shown.load()) / static_cast<double>(rate_.load()) : 0.0;
}

bool Recorder::recordingVoice(int voice) const {
    const Channel* c = voice >= 0 && voice < kMaxVoices ? channels_[static_cast<std::size_t>(voice)].load() : nullptr;
    return c && c->shown.load() > 0;
}

void Recorder::choose(const fs::path& path) {
    playing_ = false;
    ask([this, path] { loadChosen(path); });
}

void Recorder::eject() {
    playing_ = false;
    ask([this] {
        scan_.reset();
        player_.reset();
        length_ = 0.0;
        startPlayback(0);
        const std::lock_guard lock(mutex_);
        chosen_.clear();
        peaks_.clear();
    });
}

fs::path Recorder::chosen() const {
    const std::lock_guard lock(mutex_);
    return chosen_;
}

void Recorder::play() {
    if (mixWanted_) {
        const std::lock_guard lock(mutex_);
        playAfterRecording_ = true;
        mixWanted_ = false;
        return;
    }
    if (length_ <= 0.0) return;
    if (position() >= length_ - 0.001) {
        ask([this] { startPlayback(0); });
        feedDone_ = false;  // or the audio thread would still see the end
    }
    playing_ = true;
}

void Recorder::pause() { playing_ = false; }

void Recorder::seek(double share) {
    const double seconds = std::clamp(share, 0.0, 1.0) * length_;
    ask([this, seconds] { startPlayback(static_cast<uint64_t>(seconds * static_cast<double>(rate_.load()))); });
}

double Recorder::position() const { return static_cast<double>(playFrame_.load()) / static_cast<double>(rate_.load()); }

std::vector<float> Recorder::picture(int count) const {
    std::vector<float> out(static_cast<std::size_t>(std::max(0, count)), 0.f);
    const std::lock_guard lock(mutex_);
    if (peaks_.empty() || out.empty()) return out;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const std::size_t from = i * peaks_.size() / out.size();
        const std::size_t to = std::max(from + 1, (i + 1) * peaks_.size() / out.size());
        for (std::size_t k = from; k < std::min(to, peaks_.size()); ++k) out[i] = std::max(out[i], peaks_[k]);
    }
    return out;
}

std::optional<std::string> Recorder::takeMessage() {
    const std::lock_guard lock(mutex_);
    if (messages_.empty()) return std::nullopt;
    std::string m = std::move(messages_.front());
    messages_.pop_front();
    return m;
}

void Recorder::settle() {
    std::promise<void> done;
    ask([this, &done] {
        while (work()) {}
        done.set_value();
    });
    done.get_future().wait();
}

// --- The audio thread's side -------------------------------------------------------------------

void Recorder::prepare(float sampleRate) {
    for (auto& slot : channels_) {
        Channel* c = slot.load();
        if (!c || !c->capturing) continue;
        Event stop;
        stop.kind = Event::Kind::Stop;
        stop.midi.frame = c->frames;
        c->events.push(stop);
        c->capturing = false;
        c->shown = 0;
    }
    if (rate_.exchange(sampleRate) == sampleRate) return;
    playing_ = false;
    ask([this] {
        if (!chosen().empty()) loadChosen(chosen());
    });
}

const float* Recorder::playBlock(int frames) {
    const float step = 1.f / (0.005f * rate_.load(std::memory_order_relaxed));
    if (flush_.load(std::memory_order_acquire) && playGain_ <= 0.f) {
        playSound_.clear();
        flush_.store(false, std::memory_order_release);
    }
    const bool wanted = playing_ && !flush_;
    if (!wanted && playGain_ <= 0.f) return nullptr;
    const bool all = feedDone_.load(std::memory_order_acquire);
    if (playGain_ <= 0.f && !all && playSound_.size() < 2 * frames) return nullptr;  // still being read from the disk
    uint64_t at = playFrame_;
    if (playGain_ <= 0.f && at == 0) playGain_ = 1.f;  // the beginning of a recording needs no fade
    int i = 0;
    for (; i < frames; ++i) {
        playGain_ = std::clamp(playGain_ + (wanted ? step : -step), 0.f, 1.f);
        float l = 0.f, r = 0.f;
        if (playGain_ <= 0.f || !playSound_.pop(l) || !playSound_.pop(r)) break;
        ++at;
        playOut_[static_cast<std::size_t>(2 * i)] = l * playGain_;
        playOut_[static_cast<std::size_t>(2 * i + 1)] = r * playGain_;
    }
    if (i < frames && (all || !wanted)) playGain_ = 0.f;
    std::fill(playOut_.begin() + 2 * i, playOut_.begin() + 2 * frames, 0.f);
    playFrame_ = at;
    if (wanted && all && playSound_.size() == 0) {
        playing_ = false;
        playGain_ = 0.f;
    }
    return playOut_.data();
}

void Recorder::capture(Channel& c, bool wanted, const float* left, const float* right, int stride, int frames, float bpm,
                       Voice* voice) {
    if (c.capturing && !wanted) {
        Event stop;
        stop.kind = Event::Kind::Stop;
        stop.midi.frame = c.frames;
        if (!c.events.push(stop)) return;  // try again with the next block
        c.capturing = false;
        c.shown = 0;
    }
    if (!wanted) return;
    if (!c.capturing) {
        Event start;
        start.kind = Event::Kind::Start;
        start.rate = rate_;
        start.midi.bpm = bpm;
        c.withSound = !voice || c.withSound;
        start.midi.data1 = c.withSound ? 1 : 0;
        start.midi.data2 = voice ? 1 : 0;
        if (!c.events.push(start)) return;
        c.capturing = true;
        c.frames = 0;
        c.bpm = bpm;
    }
    // A disk that hangs for seconds costs these blocks. The rest of the recording goes on.
    if (c.withSound && c.sound.size() + 2 * frames >= (1 << 19) - 1) {
        c.lost = true;
        return;
    }
    const auto put = [&](const TimedMidi& m) {
        Event e;
        e.midi = m;
        if (!c.events.push(e)) c.lost = true;
    };
    if (voice) {
        if (bpm != c.bpm) put({c.frames, 0, 0, 0, bpm});
        c.bpm = bpm;
        if (c.frames == 0) voice->eachPlayedBefore([&](const MidiEvent& e) { put({0, e.status, e.data1, e.data2, 0.f}); });
        for (const MidiEvent& e : voice->played())
            put({c.frames + static_cast<uint64_t>(e.sampleOffset), e.status, e.data1, e.data2, 0.f});
    }
    if (c.withSound)
        for (int i = 0; i < frames; ++i) {
            c.sound.push(left[i * stride]);
            c.sound.push(right[i * stride]);
        }
    c.frames += static_cast<uint64_t>(frames);
    c.shown = c.frames;
}

void Recorder::recordBlock(const float* mix, int frames, float bpm, VoiceManager& voices) {
    if (Channel* c = channels_[kMix].load(std::memory_order_acquire))
        // A recording that was playing fades out first, or its last bit would be in the new one.
        capture(*c, mixWanted_ && playGain_ <= 0.f, mix, mix + 1, 2, frames, bpm, nullptr);
    for (int v = 0; v < kMaxVoices; ++v) {
        const std::size_t k = static_cast<std::size_t>(v);
        Channel* c = channels_[k].load(std::memory_order_acquire);
        if (!c) continue;
        const bool files = voiceWav_[k] || voiceMidi_[k];
        // What is saved is settled when the recording starts.
        if (!c->capturing) c->withSound = voiceWav_[k];
        const bool on = v < voices.voiceCount() && voices.voice(v).looper().recording() && (files || c->capturing);
        capture(*c, on, voices.left(v), voices.right(v), 1, frames, bpm, &voices.voice(v));
    }
}

// --- The file thread ---------------------------------------------------------------------------

void Recorder::ask(std::function<void()> job) {
    {
        const std::lock_guard lock(mutex_);
        jobs_.push_back(std::move(job));
    }
    wake_.notify_one();
}

void Recorder::tell(std::string message) {
    const std::lock_guard lock(mutex_);
    if (messages_.size() < 20) messages_.push_back(std::move(message));
}

void Recorder::run() {
    std::unique_lock lock(mutex_);
    for (;;) {
        if (!jobs_.empty()) {
            const std::function<void()> job = std::move(jobs_.front());
            jobs_.pop_front();
            lock.unlock();
            job();
            lock.lock();
            continue;
        }
        const bool last = quit_;
        lock.unlock();
        const bool busy = work();
        lock.lock();
        if (last) return;
        wake_.wait_for(lock, std::chrono::milliseconds(busy || anyOpen() ? 5 : 50), [&] { return !jobs_.empty() || quit_; });
    }
}

bool Recorder::anyOpen() const {
    return std::any_of(channels_.begin(), channels_.end(), [](const std::atomic<Channel*>& c) { return c.load() && c.load()->open; });
}

/// Move everything that waits. Returns whether there is more to come soon.
bool Recorder::work() {
    bool busy = false;
    for (int i = 0; i < kChannels; ++i) busy = drain(i) || busy;
    bool playNow = false;
    {
        const std::lock_guard lock(mutex_);
        const Channel* mix = channels_[kMix].load();
        playNow = playAfterRecording_ && mix && !mix->open && mix->shown == 0 && !chosen_.empty();
        if (playNow) playAfterRecording_ = false;
    }
    if (playNow) play();
    feedPlayback();
    scan();
    return busy || scan_.has_value();
}

bool Recorder::drain(int index) {
    Channel* slot = channels_[static_cast<std::size_t>(index)].load(std::memory_order_acquire);
    if (!slot) return false;
    Channel& c = *slot;
    // The size comes first. Whatever ends the recording before one of these samples is then in the events already.
    uint64_t have = static_cast<uint64_t>(c.sound.size() / 2);
    const auto writeSound = [&](uint64_t frames) {
        std::vector<float> part;
        while (frames > 0) {
            const std::size_t n = static_cast<std::size_t>(std::min<uint64_t>(frames, kPeakFrames));
            part.resize(2 * n);
            for (float& x : part) c.sound.pop(x);
            frames -= n;
            c.written += n;
            if (c.wav && !c.wav->write(part)) {
                tell(c.wav->full() ? "The recording has reached the size limit of a WAV file, so it ends here."
                                   : "The disk is full. The recording ends here.");
                c.wav->close();
                c.wav.reset();
                c.failed = true;
                if (index == kMix) mixWanted_ = false;
            }
            if (index != kMix) continue;
            float peak = 0.f;
            for (const float x : part) peak = std::max(peak, std::fabs(x));
            const std::lock_guard lock(mutex_);
            peaks_.push_back(std::min(peak, 1.f));
        }
    };
    bool busy = have > 0;
    for (Event e; c.events.pop(e);) {
        busy = true;
        if (e.kind == Event::Kind::Start) beginFile(index, e);
        if (e.kind == Event::Kind::Midi) c.notes.push_back(e.midi);
        if (e.kind == Event::Kind::Stop) {
            const uint64_t rest = std::min(have, e.midi.frame - std::min(e.midi.frame, c.written));
            writeSound(rest);
            have -= rest;
            endFile(index, e.midi.frame);
        }
    }
    writeSound(have);
    if (c.lost.exchange(false)) tell("The disk couldn't keep up. A part of the recording is missing.");
    // Twice a second, so that a crash costs next to nothing.
    if (c.wav && c.written > c.updated + static_cast<uint64_t>(c.rate / 2)) {
        c.wav->update();
        c.updated = c.written;
    }
    return busy;
}

void Recorder::beginFile(int index, const Event& e) {
    Channel& c = *channels_[static_cast<std::size_t>(index)].load();
    {
        const std::lock_guard lock(mutex_);
        const Source& s = sources_[static_cast<std::size_t>(index)];
        c.format = s.format;
        c.title = s.name;
        if (index == kMix) {
            peaks_.clear();
            chosen_.clear();
        }
    }
    if (index == kMix) {
        scan_.reset();
        player_.reset();
        length_ = 0.0;
        playFrame_ = 0;
    }
    c.format.wav = e.midi.data1 != 0;
    c.format.midi = c.format.midi && e.midi.data2 != 0;
    c.open = true;
    c.failed = false;
    c.written = c.updated = 0;
    c.rate = static_cast<double>(e.rate);
    c.notes.assign(1, TimedMidi{0, 0, 0, 0, e.midi.bpm});
    const fs::path folder = recordFolder(c.format);
    std::error_code ec;
    fs::create_directories(folder, ec);
    const std::string name = recordingName(std::chrono::system_clock::to_time_t(std::chrono::system_clock::now()), c.title);
    c.base = folder / name;
    for (int n = 2; n < 100 && (fs::exists(c.base.string() + ".wav", ec) || fs::exists(c.base.string() + ".mid", ec)); ++n)
        c.base = folder / (name + "-" + std::to_string(n));
    c.wav.reset();
    if (!c.format.wav) return;
    c.wav = WavWriter::create(c.base.string() + ".wav", static_cast<int>(std::lround(e.rate)), c.format.bits);
    if (c.wav) return;
    c.failed = true;
    tell("Can't record in " + folder.string() + ". Choose another folder.");
    if (index == kMix) mixWanted_ = false;
}

void Recorder::endFile(int index, uint64_t frames) {
    Channel& c = *channels_[static_cast<std::size_t>(index)].load();
    if (!c.open) return;
    c.open = false;
    bool ok = !c.failed;
    const bool clipped = c.wav && c.wav->clipped();
    const bool hasWav = c.format.wav && fs::exists(c.base.string() + ".wav");
    if (c.wav) ok = c.wav->close() && ok;
    c.wav.reset();
    if (c.format.midi) {
        const bool wrote = writeBytes(c.base.string() + ".mid", midiFile(c.notes, frames, c.rate, c.title));
        if (!wrote && ok) tell("Can't record in " + c.base.parent_path().string() + ". Choose another folder.");
        ok = ok && wrote;
    }
    c.notes.clear();
    ++filesWritten_;
    if (ok) {
        tell("Saved " + c.base.filename().string() + (c.format.wav ? ".wav" : "") + (c.format.wav && c.format.midi ? " and" : "") +
             (c.format.midi ? " .mid" : "") + " in " + c.base.parent_path().string() + "." +
             (clipped ? " It was too loud in places. Record in 32 bits, or turn the track down." : ""));
    }
    if (index == kMix && hasWav) loadChosen(c.base.string() + ".wav");
}

void Recorder::loadChosen(const fs::path& path) {
    auto reader = WavReader::open(path);
    bool known = false;
    {
        const std::lock_guard lock(mutex_);
        known = chosen_.empty() && !peaks_.empty();  // it was just recorded, and drawn along the way
        chosen_ = reader ? path : fs::path{};
        if (!known || !reader) peaks_.clear();
    }
    scan_.reset();
    player_.reset();
    length_ = 0.0;
    if (!reader) {
        tell(path.filename().string() + " can't be played.");
        return;
    }
    if (!known) scan_ = WavReader::open(path);
    player_.emplace(std::move(*reader), static_cast<double>(rate_.load()));
    startPlayback(0);
    length_ = static_cast<double>(player_->frames()) / static_cast<double>(rate_.load());
}

/// Make the player go on from `frame`, once the audio thread has thrown away what was queued.
void Recorder::startPlayback(uint64_t frame) {
    seekTo_ = frame;
    fedAll_ = false;
    feedDone_ = false;
    flush_ = true;
}

void Recorder::feedPlayback() {
    if (!player_ || flush_.load(std::memory_order_acquire)) return;
    if (seekTo_) {
        player_->seek(*seekTo_);
        playFrame_ = std::min(*seekTo_, player_->frames());
        seekTo_.reset();
    }
    std::array<float, 2048> part{};
    while (!fedAll_ && playSound_.size() + static_cast<int>(part.size()) < (1 << 17) - 1) {
        const std::size_t got = player_->read(part);
        for (std::size_t i = 0; i < 2 * got; ++i) playSound_.push(part[i]);
        if (got > 0) continue;
        fedAll_ = true;
        feedDone_.store(true, std::memory_order_release);
    }
}

/// Look at the next piece of a chosen recording to draw it. Long ones take a moment, so this goes step by step.
void Recorder::scan() {
    if (!scan_) return;
    std::array<float, 2 * kPeakFrames> part{};
    for (int i = 0; i < 100; ++i) {
        const std::size_t got = scan_->read(part);
        if (got == 0) {
            scan_.reset();
            return;
        }
        float peak = 0.f;
        for (std::size_t k = 0; k < 2 * got; ++k) peak = std::max(peak, std::fabs(part[k]));
        const std::lock_guard lock(mutex_);
        peaks_.push_back(std::min(peak, 1.f));
    }
}

}  // namespace synth
