// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/audio_engine.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace test {

constexpr float kRate = 48000.f;

/// While true, allocations made by this thread are counted in trappedAllocations.
extern thread_local bool allocationTrap;
extern std::atomic<int> trappedAllocations;

/// Set a variable of the environment, or remove it when `value` is empty.
inline void setVariable(const char* name, const std::filesystem::path& value) {
#ifdef _WIN32
    _wputenv_s(std::filesystem::path(name).c_str(), value.c_str());
#else
    if (value.empty()) unsetenv(name);
    else setenv(name, value.c_str(), 1);
#endif
}

inline std::unique_ptr<synth::AudioEngine> makeEngine(float rate = kRate) {
    auto e = std::make_unique<synth::AudioEngine>();
    e->prepare(rate, 256);
    return e;
}

/// Render interleaved stereo in 256-sample blocks. `events` all go into the first block.
inline std::vector<float> render(synth::AudioEngine& e, int frames, std::vector<synth::MidiEvent> events = {}) {
    std::vector<float> out(static_cast<std::size_t>(frames) * 2);
    for (int at = 0; at < frames; at += 256) {
        const int n = std::min(256, frames - at);
        e.process(out.data() + at * 2, n, at == 0 ? events.data() : nullptr, at == 0 ? static_cast<int>(events.size()) : 0);
    }
    return out;
}

inline float peak(const std::vector<float>& x, std::size_t from = 0) {
    float p = 0.f;
    for (std::size_t i = from; i < x.size(); ++i) p = std::max(p, std::isfinite(x[i]) ? std::fabs(x[i]) : 1.0e30f);
    return p;
}
inline float rms(const std::vector<float>& x, std::size_t from = 0) {
    double sum = 0;
    for (std::size_t i = from; i < x.size(); ++i) sum += static_cast<double>(x[i]) * x[i];
    return static_cast<float>(std::sqrt(sum / static_cast<double>(std::max<std::size_t>(1, x.size() - from))));
}
/// Largest jump between neighbors: a click shows up as a big one.
inline float biggestStep(const std::vector<float>& x, std::size_t from = 1) {
    float s = 0.f;
    for (std::size_t i = std::max<std::size_t>(1, from); i < x.size(); ++i) s = std::max(s, std::fabs(x[i] - x[i - 1]));
    return s;
}
inline std::vector<float> leftOf(const std::vector<float>& stereo) {
    std::vector<float> l;
    for (std::size_t i = 0; i < stereo.size(); i += 2) l.push_back(stereo[i]);
    return l;
}
inline std::vector<float> sine(float hz, int n, float amp = 1.f) {
    std::vector<float> x(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
        x[static_cast<std::size_t>(i)] = amp * static_cast<float>(std::sin(6.283185307 * hz * i / kRate));
    return x;
}
inline int risingCrossings(const std::vector<float>& x) {
    int n = 0;
    for (std::size_t i = 1; i < x.size(); ++i) n += x[i - 1] < 0.f && x[i] >= 0.f;
    return n;
}

/// Run a mono module over a buffer in blocks.
inline std::vector<float> run(synth::Module& m, std::vector<float> x, int block = 256) {
    const synth::Context ctx;
    for (std::size_t at = 0; at < x.size(); at += static_cast<std::size_t>(block)) {
        auto b = synth::monoBlock(x.data() + at, static_cast<int>(std::min(x.size() - at, static_cast<std::size_t>(block))));
        m.process(b, ctx);
    }
    return x;
}
/// Run a stereo effect over a mono input. `each` is called before every block with the sample position.
inline std::pair<std::vector<float>, std::vector<float>> run(synth::Effect& fx, const std::vector<float>& x,
                                                             const std::function<void(int)>& each = {}) {
    synth::Context ctx;
    std::vector<float> l = x, r = x;
    for (std::size_t at = 0; at < x.size(); at += 256) {
        if (each) each(static_cast<int>(at));
        fx.process(l.data() + at, r.data() + at, static_cast<int>(std::min<std::size_t>(256, x.size() - at)), ctx);
    }
    return {l, r};
}

/// A folder that disappears with the test.
/// Checked builds run many times slower, so the longest tests take larger steps there.
#if defined(__SANITIZE_THREAD__) || defined(__SANITIZE_ADDRESS__)
constexpr bool kSlowBuild = true;
#else
constexpr bool kSlowBuild = false;
#endif

/// An empty folder for one test, which goes when the test ends.
class TempDir {
public:
    /// @param name what the folder is for. A random number behind it keeps two runs at once out of each other's files.
    explicit TempDir(const std::string& name)
        : path_(std::filesystem::temp_directory_path() / ("synthia-test-" + name + "-" + std::to_string(std::random_device{}()))) {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }
    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

}  // namespace test
