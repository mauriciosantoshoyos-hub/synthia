// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace synth {

/// @brief Treat denormal floats as zero on this thread while the object lives.
///
/// Decaying filters and reverbs drift into denormals, which can be 100 times slower to compute.
class ScopedNoDenormals {
public:
    ScopedNoDenormals() : saved_(mode()) { setMode(saved_ | kFlushToZero); }
    ~ScopedNoDenormals() { setMode(saved_); }
    ScopedNoDenormals(const ScopedNoDenormals&) = delete;
    ScopedNoDenormals& operator=(const ScopedNoDenormals&) = delete;

private:
    // The processor's register that says how to compute with floats.
#if defined(__SSE__)
    static constexpr uint64_t kFlushToZero = 0x8040;
    static uint64_t mode() { return _mm_getcsr(); }
    static void setMode(uint64_t m) { _mm_setcsr(static_cast<unsigned>(m)); }
#elif defined(__aarch64__)  // Macs with Apple chips, for example
    static constexpr uint64_t kFlushToZero = uint64_t{1} << 24;
    static uint64_t mode() {
        uint64_t m = 0;
        __asm__ volatile("mrs %0, fpcr" : "=r"(m));
        return m;
    }
    static void setMode(uint64_t m) { __asm__ volatile("msr fpcr, %0" : : "r"(m)); }
#else
    static constexpr uint64_t kFlushToZero = 0;
    static uint64_t mode() { return 0; }
    static void setMode(uint64_t) {}
#endif

    uint64_t saved_;
};

}  // namespace synth
