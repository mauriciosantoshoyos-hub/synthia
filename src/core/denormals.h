// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace synth {

/// @brief Treat denormal floats as zero on this thread while the object lives.
///
/// Decaying filters and reverbs drift into denormals, which can be 100 times slower to compute.
class ScopedNoDenormals {
public:
#if defined(__SSE__)
    ScopedNoDenormals() : saved_(_mm_getcsr()) { _mm_setcsr(saved_ | 0x8040u); }
    ~ScopedNoDenormals() { _mm_setcsr(saved_); }
#else
    ScopedNoDenormals() = default;
#endif
    ScopedNoDenormals(const ScopedNoDenormals&) = delete;
    ScopedNoDenormals& operator=(const ScopedNoDenormals&) = delete;

private:
#if defined(__SSE__)
    unsigned saved_;
#endif
};

}  // namespace synth
