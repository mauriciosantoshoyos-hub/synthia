// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace synth {

/// @brief Loudness that changes evenly over a piece, as a factor at its beginning and at its end.
struct Ramp {
    float from = 1.f, to = 1.f;
    bool operator==(const Ramp&) const = default;
};

/// @brief A stretch of a recording as it is played after editing, or silence.
struct SoundPiece {
    int64_t at = 0;      // the first sample of the recording that it needs
    int64_t frames = 0;  // how long it is
    bool silent = false;
    bool backwards = false;
    float gain = 1.f;
    std::vector<Ramp> ramps{};  // every fade that was laid over it; they multiply
    bool operator==(const SoundPiece&) const = default;
};

/// @brief An edited recording: which pieces of the original are played, one after the other.
///
/// The recording itself is never changed. So every edit can be undone, and editing an hour is as quick as a second.
struct Sound {
    std::vector<SoundPiece> pieces;
    int64_t original = 0;  // samples in the recording
    bool operator==(const Sound&) const = default;
};

/// @brief A part of a sound, in samples. `to` is the first one behind it.
struct SoundRange {
    int64_t from = 0, to = 0;
    int64_t frames() const { return to - from; }
    bool operator==(const SoundRange&) const = default;
};

/// @brief Return a recording as it is.
Sound wholeSound(int64_t frames);
int64_t soundFrames(const Sound& s);
/// Whether nothing was changed.
bool untouched(const Sound& s);

// Every function below returns the edited sound. A range is cut to what there is.

/// @brief Return a part alone. This is also what Copy takes.
Sound partOf(const Sound& s, SoundRange r);
/// @brief Take a part out. What follows moves up.
Sound withoutPart(const Sound& s, SoundRange r);
/// @brief Make a part silent. Everything stays in its place.
Sound withSilence(const Sound& s, SoundRange r);
/// @brief Make everything silent but a part.
Sound withOnly(const Sound& s, SoundRange r);
/// @brief Make a part louder or quieter.
Sound withGain(const Sound& s, SoundRange r, float factor);
/// @brief Let a part begin in silence, or end in it.
Sound withFade(const Sound& s, SoundRange r, bool in);
/// @brief Turn a part around.
Sound withReversed(const Sound& s, SoundRange r);
/// @brief Put a copied part over what is at `at`. It may reach past the end.
/// @param part A part of the same recording.
Sound withPasted(const Sound& s, int64_t at, const Sound& part);
/// @brief Move everything later, or earlier when `frames` is negative. What is pushed over the edge is lost.
Sound shifted(const Sound& s, int64_t frames);
/// @brief Cut the end off, or add silence, so that the sound is `frames` long.
Sound withLength(const Sound& s, int64_t frames);

/// @brief Read a stretch of the original recording into `out`, from sample `at` on. Always asked for what exists.
using ReadOriginal = std::function<void(int64_t at, std::span<float> out)>;

/// @brief Render a part of an edited sound.
///
/// Where pieces meet that didn't belong together, each is faded for 2 ms, so that no edit clicks. Where only the
/// loudness jumps, it glides instead.
/// @param out      Interleaved samples. Behind the end of the sound they are silent.
/// @param channels How many there are, in `out` and in what `read` brings.
/// @param rate     Samples per second, for the length of those fades.
void renderSound(const Sound& s, int64_t from, std::span<float> out, int channels, double rate, const ReadOriginal& read);

/// @brief Return the loudest sample of the original between two places.
using PeakOfOriginal = std::function<float(int64_t from, int64_t to)>;
/// @brief Return the loudest sample of an edited sound in a part of it. For pictures, and for “As loud as possible”.
float soundPeak(const Sound& s, SoundRange r, const PeakOfOriginal& peak);

/// @brief The versions of a sound, from the original to the newest.
struct EditHistory {
    std::vector<Sound> versions;
    std::size_t now = 0;
    const Sound& sound() const { return versions[now]; }
    bool canUndo() const { return now > 0; }
    bool canRedo() const { return now + 1 < versions.size(); }
};
EditHistory newHistory(int64_t frames);
/// @brief Return the history with one more version. What was undone before is forgotten. A version that is no
/// different is left out.
EditHistory withVersion(const EditHistory& h, Sound s);
/// @brief Return the history one step back or forward, if there is one.
EditHistory undone(const EditHistory& h);
EditHistory redone(const EditHistory& h);

}  // namespace synth
