// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef SYNTH_WITH_DPF
#include "DistrhoUI.hpp"
#include "gui/app.h"
#include "gui/theme.h"

START_NAMESPACE_DISTRHO

class SynthUI : public UI {
public:
    SynthUI() : UI(1600, 1000) {}
    void onDisplay() override {}
};

UI* createUI() { return new SynthUI(); }

END_NAMESPACE_DISTRHO

#endif
