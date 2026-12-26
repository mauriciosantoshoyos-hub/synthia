// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/threads.h"

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace synth {

void raiseThreadPriority() {
#if defined(_WIN32)
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);  // as SDL does for its audio thread
#elif defined(__linux__)
    // Best effort: without real-time permission (rtkit or the audio group) this quietly does nothing.
    sched_param priority{};
    priority.sched_priority = 5;
    (void)pthread_setschedparam(pthread_self(), SCHED_FIFO, &priority);
#endif
}

void lowerThreadPriority() {
#if defined(_WIN32)
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
#elif defined(__linux__)
    // On Linux this is about the calling thread alone.
    setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), 10);
#endif
}

}  // namespace synth
