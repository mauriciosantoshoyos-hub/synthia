// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/audio_engine.h"
#include "gui/analysis.h"

#include <array>
#include <cstddef>
#include <deque>
#include <span>
#include <string>
#include <vector>

namespace synth {

// --- What the visualizer knows about frequencies --------------------------------------------------

/// Bands of a third of an octave, from 20 Hz to 20 kHz. That is about as finely as the ear tells sounds apart.
constexpr int kBands = 31;
using Bands = std::array<float, kBands>;
/// Levels below this are silence.
constexpr float kBandFloor = -100.f;

/// @brief Return the middle of a band in Hz.
float bandHz(int band);

/// @brief Return the power in each band, where 1 is a sine of full scale on both sides.
/// @param left,right The same number of samples. The last ones are used, as many as `fourier` takes.
Bands bandPowers(const Fourier& fourier, std::span<const float> left, std::span<const float> right, float sampleRate);

/// @brief Return how loud a band is in a finished song, compared with the band at 1 kHz, in decibels.
///
/// After Pestana et al., "Spectral characteristics of popular commercial recordings 1950-2010" (AES 135): the
/// spectrum falls by 5 dB per octave from 100 Hz to 4 kHz, which is 2 dB for bands that get wider with the frequency.
/// It falls faster above that, and has a steep end below 60 Hz. The paper gives no numbers for both ends, so those
/// are drawn after its description.
float usualDb(int band);

/// How far a band may be from that and still count as usual, in decibels. Songs differ most at both ends.
float usualSpread(int band);

/// @brief A part of the range of hearing that musicians have a name for.
struct ToneRange {
    const char* name;
    int first, last;       // bands
    const char* what;      // what one hears there
    const char* fill;      // what to do when it is empty
    const char* tame;      // and when there is too much of it
};
constexpr int kRanges = 6;
const std::array<ToneRange, kRanges>& toneRanges();
/// @brief Return the range that a band is in.
int rangeOf(int band);

enum class Coverage { Fine, Quiet, Empty, Strong };

/// @brief How the mix compares with finished songs.
struct Balance {
    bool heard = false;                         // false while there was no sound; then the rest means nothing
    float offsetDb = 0.f;                       // add it to usualDb() to compare with this mix, which may be softer
    std::array<float, kRanges> differenceDb{};  // from the usual level
    std::array<Coverage, kRanges> coverage{};
};
/// @brief Judge a mix by the average level of its bands, in decibels.
Balance judge(const Bands& levels);
/// @brief Sum a balance up in a sentence or two.
std::string balanceText(const Balance& balance);

// --- The pictures ---------------------------------------------------------------------------------

/// @brief Follows the full mix, and keeps what the visualizer shows about it.
class MixPicture {
public:
    MixPicture() { clear(); }
    /// Parts that the mix is made of: the tracks, and a recording that is being played.
    static constexpr int kParts = kMaxTracks + 1, kTape = kMaxTracks;
    static constexpr std::size_t kColumns = 500;
    static constexpr float kSeconds = 10.f;  // that they cover

    /// @brief The loudest samples in a short piece of time.
    struct Column {
        std::array<float, 2> mix{};
        std::array<float, kMaxTracks> tracks{};
    };

    /// @brief Take everything that the engine has for the visualizer since the last call.
    void follow(AudioEngine& engine);
    /// @brief Forget what was heard.
    void clear();

    /// Newest last. While nothing plays, it stands still.
    const std::deque<Column>& columns() const { return columns_; }
    /// @brief Report whether a part can be heard. What is muted isn't in the picture either.
    bool audible(int part) const { return audible_[static_cast<std::size_t>(part)]; }
    /// Average level of each band over the last seconds with sound, in decibels. This and all below are about what can be
    /// heard. A muted track is still followed, so that it is back at once.
    const Bands& average() const { return averageDb_; }
    /// Level of each band just now.
    const Bands& now() const { return nowDb_; }
    /// @brief Return which share of a band comes from a part, 0..1. They add up to 1 unless there is no sound.
    float share(int part, int band) const;
    /// @brief Return the same for a whole range.
    float shareOfRange(int part, const ToneRange& range) const;
    const Balance& balance() const { return balance_; }

private:
    static constexpr std::size_t kWindow = 16384;  // a third of a second, or low notes would run together
    static constexpr std::size_t kHop = 4096;      // new samples from one look to the next
    using Pair = std::array<std::vector<float>, 2>;

    void add(const MixFrame& frame, const std::array<FinalMixer::Gains, kMaxTracks>& gains, bool tape, bool live);
    void look(float sampleRate);
    void sumUp();
    void lookAtTrack(float sampleRate);

    Fourier fourier_{kWindow};
    std::array<Pair, kMaxTracks + 1> recent_{};  // the tracks, and the mix at the end
    std::size_t fresh_ = 0;                      // samples since the last look
    std::size_t taped_ = 0;                      // of them, those with a recording
    int looks_ = 0;                              // since the sound began
    float weight_ = 0.f;                         // of the last look in the average
    std::size_t due_ = kMaxTracks;               // the next track to look at
    std::size_t quiet_ = 0;                      // samples since the last sound
    Column column_{};
    std::size_t inColumn_ = 0, columnSize_ = 960;
    std::deque<Column> columns_{};
    std::array<Bands, kParts> parts_{}, partsNow_{};  // power, on average and just now
    std::array<bool, kParts> audible_{};
    Bands averageDb_{}, nowDb_{};
    Balance balance_{};
};

}  // namespace synth
