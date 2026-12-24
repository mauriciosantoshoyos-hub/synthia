// SPDX-License-Identifier: GPL-3.0-or-later
#include "helpers.h"

#include <cstdlib>
#include <new>

thread_local bool test::allocationTrap = false;
std::atomic<int> test::trappedAllocations{0};

// Replacing the global allocator lets a test prove that rendering never allocates (spec: Testing).
void* operator new(std::size_t size) {
    if (test::allocationTrap) ++test::trappedAllocations;
    if (void* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
