// SPDX-License-Identifier: GPL-3.0-or-later
#include "tape/midi_file.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <iterator>
#include <map>

namespace synth {
namespace {

constexpr int kTicksPerBeat = 960;

using Bytes = std::vector<uint8_t>;

void putNumber(Bytes& out, uint32_t v, int bytes) {
    for (int i = bytes - 1; i >= 0; --i) out.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
/// Seven bits per byte, as MIDI files write times and lengths.
void putVariable(Bytes& out, uint32_t v) {
    v = std::min<uint32_t>(v, 0x0FFFFFFF);
    int shift = 21;
    while (shift > 0 && (v >> shift) == 0) shift -= 7;
    for (; shift > 0; shift -= 7) out.push_back(static_cast<uint8_t>(((v >> shift) & 127) | 128));
    out.push_back(static_cast<uint8_t>(v & 127));
}
void putText(Bytes& out, const std::string& s) { out.insert(out.end(), s.begin(), s.end()); }

/// Reads numbers from a file that may be cut short or damaged. Past the end it returns zeros and `failed`.
struct Reader {
    std::span<const uint8_t> data;
    std::size_t at = 0;
    bool failed = false;

    bool done() const { return failed || at >= data.size(); }
    uint8_t byte() {
        if (at >= data.size()) {
            failed = true;
            return 0;
        }
        return data[at++];
    }
    uint32_t number(int bytes) {
        uint32_t v = 0;
        for (int i = 0; i < bytes; ++i) v = v << 8 | byte();
        return v;
    }
    uint32_t variable() {
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            const uint8_t b = byte();
            v = v << 7 | (b & 127);
            if (!(b & 128)) return v;
        }
        failed = true;
        return v;
    }
    std::span<const uint8_t> take(std::size_t n) {
        n = std::min(n, data.size() - std::min(at, data.size()));
        const auto part = data.subspan(at, n);
        at += n;
        return part;
    }
};

struct Open {
    int64_t tick = 0;
    uint8_t velocity = 0;
};

/// Read one track, adding its notes to `out`. Returns its last tick.
int64_t readTrack(std::span<const uint8_t> data, int division, std::vector<LoopNote>& out) {
    constexpr std::size_t kMostNotes = 100000;
    Reader r{data};
    std::map<int, Open> open;  // by channel and note
    int64_t tick = 0;
    uint8_t running = 0;
    const auto ticksOf = [&](int64_t t) {
        return static_cast<int>(std::min<int64_t>(t * kLoopTicks / division, 1 << 30));
    };
    const auto close = [&](int key) {
        const auto it = open.find(key);
        if (it == open.end()) return;
        const int start = ticksOf(it->second.tick);
        if (out.size() < kMostNotes)
            out.push_back({start, std::max(1, ticksOf(tick) - start), static_cast<uint8_t>(key & 127), it->second.velocity});
        open.erase(it);
    };
    while (!r.done()) {
        tick += r.variable();
        uint8_t status = r.byte();
        if (r.failed) break;
        if (status < 0x80) {  // the status is left out when it repeats
            if (running == 0) break;
            --r.at;
            status = running;
        }
        if (status == 0xFF) {
            const uint8_t kind = r.byte();
            r.take(r.variable());
            if (kind == 0x2F) break;
            continue;
        }
        if (status >= 0xF0) {
            r.take(r.variable());
            running = 0;
            continue;
        }
        running = status;
        const uint8_t a = r.byte() & 127;
        const int kind = status & 0xF0;
        const uint8_t b = kind == 0xC0 || kind == 0xD0 ? 0 : r.byte() & 127;
        const int key = (status & 15) << 7 | a;
        if (kind != 0x80 && kind != 0x90) continue;
        close(key);
        if (kind == 0x90 && b > 0) open[key] = {tick, b};
    }
    while (!open.empty()) close(open.begin()->first);
    return tick;
}

}  // namespace

std::vector<uint8_t> midiFile(std::span<const TimedMidi> events, uint64_t length, double sampleRate, const std::string& name) {
    Bytes track;
    double beat = 0.0, bpm = 120.0;
    uint64_t frame = 0;
    int64_t lastTick = 0;
    /// Move on to a place in the recording and write how far that is.
    const auto advance = [&](uint64_t to) {
        to = std::max(to, frame);
        beat += static_cast<double>(to - frame) * bpm / (60.0 * sampleRate);
        frame = to;
        const int64_t tick = std::max(lastTick, static_cast<int64_t>(std::llround(beat * kTicksPerBeat)));
        putVariable(track, static_cast<uint32_t>(tick - lastTick));
        lastTick = tick;
    };
    putVariable(track, 0);
    track.insert(track.end(), {0xFF, 0x03});
    putVariable(track, static_cast<uint32_t>(name.size()));
    putText(track, name);
    std::bitset<128> on;
    for (const TimedMidi& e : events) {
        advance(std::min(e.frame, length));
        if (e.status == 0) {
            bpm = std::clamp(static_cast<double>(e.bpm), 4.0, 999.0);
            track.insert(track.end(), {0xFF, 0x51, 0x03});
            putNumber(track, static_cast<uint32_t>(std::lround(60.0e6 / bpm)), 3);
            continue;
        }
        track.insert(track.end(), {e.status, e.data1, e.data2});
        if ((e.status & 0xF0) == 0x90) on.set(e.data1 & 127, e.data2 > 0);
        if ((e.status & 0xF0) == 0x80) on.reset(e.data1 & 127);
    }
    for (std::size_t n = 0; n < on.size(); ++n) {
        if (!on.test(n)) continue;
        advance(length);
        track.insert(track.end(), {0x80, static_cast<uint8_t>(n), 0});
    }
    advance(length);  // the file is as long as the recording, silence at the end included
    track.insert(track.end(), {0xFF, 0x2F, 0x00});

    Bytes out;
    putText(out, "MThd");
    putNumber(out, 6, 4);
    putNumber(out, 0, 2);
    putNumber(out, 1, 2);
    putNumber(out, kTicksPerBeat, 2);
    putText(out, "MTrk");
    putNumber(out, static_cast<uint32_t>(track.size()), 4);
    out.insert(out.end(), track.begin(), track.end());
    return out;
}

std::optional<MidiNotes> readMidiNotes(std::span<const uint8_t> file) {
    Reader r{file};
    if (r.number(4) != 0x4D546864) return std::nullopt;  // "MThd"
    Reader head{r.take(r.number(4))};
    head.number(4);  // the format and the number of tracks don't matter here
    const int division = static_cast<int>(head.number(2));
    if (head.failed || division == 0 || division >= 0x8000) return std::nullopt;
    MidiNotes out;
    while (!r.done()) {
        const bool isTrack = r.number(4) == 0x4D54726B;  // "MTrk"
        const auto part = r.take(r.number(4));
        if (!isTrack) continue;
        const int64_t end = readTrack(part, division, out.notes);
        out.beats = std::max(out.beats, static_cast<double>(end) / division);
    }
    std::stable_sort(out.notes.begin(), out.notes.end(), [](const LoopNote& a, const LoopNote& b) { return a.start < b.start; });
    return out;
}

FittedLoop fitLoop(const MidiNotes& all) {
    double end = 0.0;
    for (const LoopNote& n : all.notes) end = std::max(end, (static_cast<double>(n.start) + n.length) / kLoopTicks);
    FittedLoop out;
    // A last note that hangs over a little doesn't make the loop twice as long.
    while (out.bars < static_cast<int>(std::size(kLoopBars)) - 1 && 4.0 * kLoopBars[out.bars] < end - 0.25) ++out.bars;
    const int last = 4 * kLoopBars[out.bars] * kLoopTicks;
    for (const LoopNote& n : all.notes)
        if (n.start < last && out.notes.size() < Looper::kCapacity) out.notes.push_back(n);
    return out;
}

}  // namespace synth
