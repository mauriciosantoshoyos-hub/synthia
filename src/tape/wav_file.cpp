// SPDX-License-Identifier: GPL-3.0-or-later
#include "tape/wav_file.h"

#include "core/files.h"

#include "engine/wav_writer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>

namespace synth {
namespace {

uint32_t littleEndian(const uint8_t* p, int bytes) {
    uint32_t v = 0;
    for (int i = bytes - 1; i >= 0; --i) v = v << 8 | p[i];
    return v;
}

/// Return noise between -1 and 1 that is densest around 0.
float triangularNoise(uint32_t& state) {
    const auto draw = [&] {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(state >> 8) / 16777216.f;
    };
    return draw() - draw();
}

/// Read one sample of a WAV file, 16, 24 or 32 bits long.
float sampleAt(const uint8_t* p, int bits) {
    if (bits == 16) return static_cast<float>(static_cast<int16_t>(littleEndian(p, 2))) / 32768.f;
    if (bits == 24) return static_cast<float>(static_cast<int32_t>(littleEndian(p, 3) << 8) >> 8) / 8388608.f;
    float v = 0.f;
    std::memcpy(&v, p, 4);
    return std::isfinite(v) ? v : 0.f;
}

}  // namespace

std::vector<uint8_t> wavBytes(std::span<const float> samples, int bits, uint32_t& random, bool& clipped) {
    const std::size_t size = static_cast<std::size_t>(bits / 8);
    std::vector<uint8_t> out(samples.size() * size);
    if (bits == 32) {
        if (!samples.empty()) std::memcpy(out.data(), samples.data(), out.size());
        return out;
    }
    const float scale = bits == 16 ? 32768.f : 8388608.f;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        // Silence stays silent. Anything else gets noise in 16 bits, or quiet tails would crackle.
        const float noise = bits == 16 && samples[i] != 0.f ? triangularNoise(random) : 0.f;
        const float x = std::round(samples[i] * scale + noise);
        clipped = clipped || std::fabs(samples[i]) > 1.f;
        const int32_t v = static_cast<int32_t>(std::clamp(x, -scale, scale - 1.f));
        for (std::size_t b = 0; b < size; ++b) out[i * size + b] = static_cast<uint8_t>(v >> (8 * b));
    }
    return out;
}

std::optional<WavWriter> WavWriter::create(const std::filesystem::path& path, int sampleRate, int bits, int channels) {
    WavWriter w;
    w.file_.reset(openFile(path, "wbx"));  // x: never write over another recording
    w.rate_ = sampleRate;
    w.bits_ = bits;
    w.channels_ = channels;
    if (!w.file_ || !w.update()) return std::nullopt;
    return w;
}

bool WavWriter::write(std::span<const float> stereo) {
    const std::vector<uint8_t> bytes = wavBytes(stereo, bits_, random_, clipped_);
    if (bytes_ + bytes.size() > std::numeric_limits<uint32_t>::max() - 64) {
        full_ = true;
        return false;
    }
    const std::size_t written = std::fwrite(bytes.data(), 1, bytes.size(), file_.get());
    const std::size_t frame = static_cast<std::size_t>(channels_ * bits_ / 8);
    bytes_ += written / frame * frame;
    return written == bytes.size();
}

bool WavWriter::update() {
    const WavHeader h = wavHeader(static_cast<uint32_t>(bytes_), static_cast<uint32_t>(channels_), static_cast<uint32_t>(rate_), static_cast<uint32_t>(bits_));
    std::FILE* f = file_.get();
    const bool ok = seekFile(f, 0) && std::fwrite(h.data(), 1, h.size(), f) == h.size();
    return seekFile(f, static_cast<int64_t>(h.size() + bytes_)) && std::fflush(f) == 0 && ok;
}

bool WavWriter::close() {
    const bool ok = update();
    return std::fclose(file_.release()) == 0 && ok;
}

std::optional<WavReader> WavReader::open(const std::filesystem::path& path) {
    WavReader r;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) return std::nullopt;
    const uint64_t size = std::filesystem::file_size(path, ec);
    r.file_.reset(openFile(path, "rb"));
    std::array<uint8_t, 12> riff{};
    if (ec || !r.file_ || std::fread(riff.data(), 1, 12, r.file_.get()) != 12) return std::nullopt;
    if (std::memcmp(riff.data(), "RIFF", 4) != 0 || std::memcmp(riff.data() + 8, "WAVE", 4) != 0) return std::nullopt;
    bool known = false;
    for (;;) {
        std::array<uint8_t, 8> chunk{};
        if (std::fread(chunk.data(), 1, 8, r.file_.get()) != 8) return std::nullopt;
        const uint32_t length = littleEndian(chunk.data() + 4, 4);
        if (std::memcmp(chunk.data(), "data", 4) == 0) {
            if (!known) return std::nullopt;
            r.dataAt_ = tellFile(r.file_.get());
            // The header may promise more than there is, if the recording was cut off.
            const uint64_t there = std::min<uint64_t>(length, size - std::min(size, static_cast<uint64_t>(r.dataAt_)));
            r.frames_ = there / static_cast<uint64_t>(r.channels_ * r.bits_ / 8);
            return r;
        }
        std::array<uint8_t, 40> body{};
        const std::size_t part = std::min<std::size_t>(length, body.size());
        const int64_t next = tellFile(r.file_.get()) + static_cast<int64_t>(length) + (length & 1);
        if (std::memcmp(chunk.data(), "fmt ", 4) == 0) {
            if (part < 16 || std::fread(body.data(), 1, part, r.file_.get()) != part) return std::nullopt;
            uint32_t format = littleEndian(body.data(), 2);
            if (format == 0xFFFE && part >= 26) format = littleEndian(body.data() + 24, 2);  // the long form
            r.channels_ = static_cast<int>(littleEndian(body.data() + 2, 2));
            r.rate_ = static_cast<int>(littleEndian(body.data() + 4, 4));
            r.bits_ = static_cast<int>(littleEndian(body.data() + 14, 2));
            const bool whole = format == 1 && (r.bits_ == 16 || r.bits_ == 24);
            known = (whole || (format == 3 && r.bits_ == 32)) && (r.channels_ == 1 || r.channels_ == 2) &&
                    r.rate_ >= 8000 && r.rate_ <= 384000;
            if (!known) return std::nullopt;
        }
        if (!seekFile(r.file_.get(), next)) return std::nullopt;
    }
}

void WavReader::seek(uint64_t frame) {
    at_ = std::min(frame, frames_);
    seekFile(file_.get(), dataAt_ + static_cast<int64_t>(at_ * static_cast<uint64_t>(channels_ * bits_ / 8)));
}

std::size_t WavReader::read(std::span<float> stereo) {
    const std::size_t sample = static_cast<std::size_t>(bits_ / 8), frame = sample * static_cast<std::size_t>(channels_);
    const std::size_t want = static_cast<std::size_t>(std::min<uint64_t>(stereo.size() / 2, frames_ - at_));
    std::vector<uint8_t> bytes(want * frame);
    const std::size_t got = std::fread(bytes.data(), 1, bytes.size(), file_.get()) / frame;
    for (std::size_t i = 0; i < got; ++i) {
        const uint8_t* p = bytes.data() + i * frame;
        stereo[2 * i] = sampleAt(p, bits_);
        stereo[2 * i + 1] = channels_ == 2 ? sampleAt(p + sample, bits_) : stereo[2 * i];
    }
    at_ += got;
    return got;
}

SoundReader::SoundReader(WavReader reader, Sound sound)
    : reader_(std::move(reader)), sound_(std::move(sound)), plain_(sound_.original == 0 || untouched(sound_)),
      frames_(plain_ ? reader_.frames() : static_cast<uint64_t>(soundFrames(sound_))) {}

void SoundReader::seek(uint64_t frame) {
    at_ = std::min(frame, frames_);
    if (plain_) reader_.seek(at_);
}

std::size_t SoundReader::read(std::span<float> stereo) {
    if (plain_) return reader_.read(stereo);
    const std::size_t count = static_cast<std::size_t>(std::min<uint64_t>(stereo.size() / 2, frames_ - at_));
    renderSound(sound_, static_cast<int64_t>(at_), stereo.first(2 * count), 2, sampleRate(), [&](int64_t from, std::span<float> out) {
        reader_.seek(static_cast<uint64_t>(from));
        const std::size_t got = reader_.read(out);
        std::fill(out.begin() + static_cast<std::ptrdiff_t>(2 * got), out.end(), 0.f);
    });
    at_ += count;
    return count;
}

RateConverter::RateConverter(SoundReader reader, double outputRate)
    : reader_(std::move(reader)), step_(static_cast<double>(reader_.sampleRate()) / outputRate), buffer_(4096) {
    seek(0);
}

uint64_t RateConverter::frames() const { return static_cast<uint64_t>(static_cast<double>(reader_.frames()) / step_); }

void RateConverter::seek(uint64_t outputFrame, uint64_t end) {
    const uint64_t all = end > 0 ? std::min(end, frames()) : frames();
    outputFrame = std::min(outputFrame, all);
    left_ = all - outputFrame;
    const double place = static_cast<double>(outputFrame) * step_;
    const uint64_t whole = static_cast<uint64_t>(place);
    t_ = place - static_cast<double>(whole);
    reader_.seek(whole > 0 ? whole - 1 : 0);
    bufferAt_ = bufferSize_ = 0;
    history_[0] = whole > 0 ? next() : Frame{};
    for (int i = 1; i < 4; ++i) history_[i] = next();
}

RateConverter::Frame RateConverter::next() {
    if (bufferAt_ == bufferSize_) {
        bufferSize_ = 2 * reader_.read(buffer_);
        bufferAt_ = 0;
        if (bufferSize_ == 0) return {};
    }
    const Frame f{buffer_[bufferAt_], buffer_[bufferAt_ + 1]};
    bufferAt_ += 2;
    return f;
}

std::size_t RateConverter::read(std::span<float> stereo) {
    const std::size_t count = static_cast<std::size_t>(std::min<uint64_t>(stereo.size() / 2, left_));
    /// A smooth curve through four neighbors. At t = 0 it is exactly the second one.
    const auto curve = [](float a, float b, float c, float d, float t) {
        const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * t + c2) * t + c1) * t + b;
    };
    for (std::size_t i = 0; i < count; ++i) {
        const float t = static_cast<float>(t_);
        const Frame* h = history_;
        stereo[2 * i] = curve(h[0].l, h[1].l, h[2].l, h[3].l, t);
        stereo[2 * i + 1] = curve(h[0].r, h[1].r, h[2].r, h[3].r, t);
        for (t_ += step_; t_ >= 1.0; t_ -= 1.0) {
            history_[0] = history_[1];
            history_[1] = history_[2];
            history_[2] = history_[3];
            history_[3] = next();
        }
    }
    left_ -= count;
    return count;
}

}  // namespace synth
