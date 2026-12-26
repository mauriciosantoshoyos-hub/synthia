// SPDX-License-Identifier: GPL-3.0-or-later
#include "standalone/display_scale.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#ifdef SYNTH_WITH_X11
#include <X11/Xlib.h>
#endif
#ifdef _WIN32
#include <windows.h>
#endif

namespace synth {
namespace {

/// Accept only scales that can be meant seriously.
float sane(double scale) { return std::isfinite(scale) && scale > 0.0 ? static_cast<float>(std::clamp(scale, 0.5, 4.0)) : 1.f; }

#ifdef SYNTH_WITH_X11
float desktopScale() {
    Display* display = XOpenDisplay(nullptr);
    if (!display) return 1.f;
    float scale = 1.f;
    if (const char* resources = XResourceManagerString(display)) {
        if (const char* line = std::strstr(resources, "Xft.dpi:")) scale = sane(std::atof(line + std::strlen("Xft.dpi:")) / 96.0);
    }
    XCloseDisplay(display);
    return scale;
}
#elif defined(_WIN32)
float desktopScale() { return sane(GetDpiForSystem() / 96.0); }
#else
float desktopScale() { return 1.f; }
#endif

}  // namespace

float displayScale() {
    if (const char* v = std::getenv("SYNTH_SCALE"); v && *v) return sane(std::atof(v));
    return desktopScale();
}

}  // namespace synth
