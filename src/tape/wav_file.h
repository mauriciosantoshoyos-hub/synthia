// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "edit/sound_edit.h"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace synth {

struct FileCloser {
    void operator()(std::FILE* f) const { std::fclose(f); }
};
using File = std::unique_ptr<std::FILE, FileCloser>;

/// @brief Turn samples into the bytes of a WAV file.
/// @param bits   16 or 24 for whole numbers, or 32 for floating point.
/// @param random State of the noise that hides the coarse steps of 16 bits. Not 0.
/// @param clipped Set when a sample was too loud for whole numbers.
std::vector<uint8_t> wavBytes(std::span<const float> samples, int bits, uint32_t& random, bool& clipped);

/// @brief Writes a stereo WAV file while it is being recorded.
///
/// The file can be played at any time, even after a crash, because its header is kept up to date.
class WavWriter {
public:
    /// @brief Create the file. Returns nothing if that isn't possible.
    /// @param channels 2, or 1 for samples that aren't interleaved.
    static std::optional<WavWriter> create(const std::filesystem::path& path, int sampleRate, int bits, int channels = 2);
    /// @brief Add interleaved samples. Returns false when the disk is full or the file has reached its limit.
    bool write(std::span<const float> stereo);
    /// @brief Bring the header up to date. Returns false when that failed.
    bool update();
    /// @brief Finish the file. Returns false when not everything could be written.
    bool close();
    bool full() const { return full_; }
    bool clipped() const { return clipped_; }

private:
    File file_;
    int rate_ = 48000, bits_ = 24, channels_ = 2;
    uint64_t bytes_ = 0;
    uint32_t random_ = 0x2545F491;
    bool full_ = false;
    bool clipped_ = false;
};

/// @brief Reads WAV files with 1 or 2 channels of 16, 24 or 32 bits, as stereo.
class WavReader {
public:
    static std::optional<WavReader> open(const std::filesystem::path& path);
    int sampleRate() const { return rate_; }
    int bits() const { return bits_; }
    uint64_t frames() const { return frames_; }
    void seek(uint64_t frame);
    /// @brief Read up to `stereo.size() / 2` frames. Returns how many there were.
    std::size_t read(std::span<float> stereo);

private:
    File file_;
    int rate_ = 48000, bits_ = 16, channels_ = 2;
    int64_t dataAt_ = 44;
    uint64_t frames_ = 0, at_ = 0;
};

/// @brief Reads a WAV file as it sounds after editing.
class SoundReader {
public:
    SoundReader(WavReader reader, Sound sound);
    /// @brief Read a file as it is.
    explicit SoundReader(WavReader reader) : SoundReader(std::move(reader), Sound{}) {}
    int sampleRate() const { return reader_.sampleRate(); }
    int bits() const { return reader_.bits(); }
    uint64_t frames() const { return frames_; }
    void seek(uint64_t frame);
    /// @brief Read up to `stereo.size() / 2` frames. Returns how many there were.
    std::size_t read(std::span<float> stereo);

private:
    WavReader reader_;
    Sound sound_;
    bool plain_;  // nothing was edited, so the file can be read straight through
    uint64_t frames_ = 0, at_ = 0;
};

/// @brief Plays a SoundReader at another sample rate.
class RateConverter {
public:
    RateConverter(SoundReader reader, double outputRate);
    /// @param end Where to stop, or 0 for the end of the sound.
    void seek(uint64_t outputFrame, uint64_t end = 0);
    /// @brief Fill `stereo`. Returns how many frames there were.
    std::size_t read(std::span<float> stereo);
    /// Length at the output rate.
    uint64_t frames() const;

private:
    struct Frame {
        float l = 0.f, r = 0.f;
    };
    Frame next();

    SoundReader reader_;
    double step_ = 1.0;  // input frames per output frame
    double t_ = 0.0;     // between history_[1] and history_[2]
    Frame history_[4]{};
    uint64_t left_ = 0;  // output frames to go
    std::vector<float> buffer_;
    std::size_t bufferAt_ = 0, bufferSize_ = 0;
};

}  // namespace synth
