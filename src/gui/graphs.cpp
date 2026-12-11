// SPDX-License-Identifier: GPL-3.0-or-later
#include "graphs.h"

#include "core/dsp.h"
#include "implot.h"
#include "theme.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace synth::ui {
namespace {

bool miniPlot(const char* id, ImVec2 size, double xmin, double xmax, double ymin, double ymax) {
    const ImPlotFlags flags = ImPlotFlags_NoLegend | ImPlotFlags_NoMenus | ImPlotFlags_NoBoxSelect |
                              ImPlotFlags_NoFrame | ImPlotFlags_NoInputs;
    if (!ImPlot::BeginPlot(id, size, flags)) return false;
    ImPlot::SetupAxes(nullptr, nullptr, ImPlotAxisFlags_NoDecorations, ImPlotAxisFlags_NoDecorations);
    ImPlot::SetupAxesLimits(xmin, xmax, ymin, ymax, ImGuiCond_Always);
    return true;
}

}  // namespace

void plotWave(const char* id, const float* y, int n, ImVec2 size) {
    if (!miniPlot(id, size, 0, n > 1 ? n - 1 : 1, -1.15, 1.15)) return;
    ImPlot::SetNextLineStyle(theme::colors().gold, 1.8f);
    ImPlot::PlotLine("##w", y, n);
    ImPlot::EndPlot();
}

void plotAdsr(float attack, float decay, float sustain, float release, ImVec2 size) {
    const int n = 128;
    std::vector<float> xs(n), ys(n);
    const float total = attack + decay + 0.4f + release;
    for (int i = 0; i < n; ++i) {
        const float t = total * static_cast<float>(i) / static_cast<float>(n - 1);
        xs[static_cast<size_t>(i)] = t;
        float y = 0.f;
        if (t < attack) {
            const float u = t / std::max(attack, 1.0e-4f);
            y = 1.f - (1.f - u) * (1.f - u);
        } else if (t < attack + decay) {
            const float u = (t - attack) / std::max(decay, 1.0e-4f);
            y = 1.f + (sustain - 1.f) * (1.f - std::exp(-3.f * u));
        } else if (t < attack + decay + 0.4f) {
            y = sustain;
        } else {
            const float u = (t - attack - decay - 0.4f) / std::max(release, 1.0e-4f);
            y = sustain * std::exp(-3.f * u);
        }
        ys[static_cast<size_t>(i)] = y;
    }
    if (!miniPlot("##adsr", size, 0, total, 0, 1.08)) return;
    ImPlot::SetNextLineStyle(theme::colors().gold, 1.8f);
    ImPlot::PlotLine("##e", xs.data(), ys.data(), n);
    ImPlot::EndPlot();
}

void plotScope(const float* y, int n, ImVec2 size) { plotWave("##scope", y, n, size); }

void plotSpectrum(const float* y, int n, ImVec2 size) {
    const int bins = 48;
    std::vector<float> mag(bins, 0.f);
    if (n > 0) {
        for (int k = 0; k < bins; ++k) {
            float re = 0.f, im = 0.f;
            const float w = 6.28318530718f * static_cast<float>(k + 1) / static_cast<float>(n);
            for (int i = 0; i < n; ++i) {
                const float a = w * static_cast<float>(i);
                re += y[i] * std::cos(a);
                im -= y[i] * std::sin(a);
            }
            mag[static_cast<size_t>(k)] = std::sqrt(re * re + im * im) / static_cast<float>(n);
        }
    }
    if (!miniPlot("##spec", size, 0, bins, 0, 0.45)) return;
    ImPlot::SetNextFillStyle(theme::colors().gold, 0.85f);
    ImPlot::PlotBars("##b", mag.data(), bins, 0.85);
    ImPlot::EndPlot();
}

void levelMeter(float peakDb, ImVec2 size) {
    const float t = clampf((peakDb + 60.f) / 66.f, 0.f, 1.f);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, theme::colors().mod);
    ImGui::ProgressBar(t, size, "");
    ImGui::PopStyleColor();
    ImGui::SameLine();
    ImGui::TextDisabled("%.1f dB", static_cast<double>(peakDb));
}

void plotLfo(const char* id, int wave, ImVec2 size) {
    const int n = 96;
    float y[96];
    for (int i = 0; i < n; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(n - 1);
        float v = 0.f;
        if (wave == 1) {
            v = t < 0.5f ? 4.f * t - 1.f : 3.f - 4.f * t;
        } else if (wave == 2) {
            v = t < 0.5f ? 1.f : -1.f;
        } else {
            v = std::sin(6.28318530718f * t);
        }
        y[i] = v;
    }
    plotWave(id, y, n, size);
}

void plotFilter(const char* id, int type, float cutoffHz, float res, bool on, ImVec2 size) {
    const int n = 96;
    float y[96];
    const float fc = std::max(cutoffHz, 20.f);
    const float q = 0.5f + res * 6.f;
    for (int i = 0; i < n; ++i) {
        const float f = 20.f * std::pow(1000.f, static_cast<float>(i) / static_cast<float>(n - 1));
        const float w = f / fc;
        float mag = 1.f;
        if (type == 0)
            mag = 1.f / std::sqrt(1.f + std::pow(w, 2.f * q));
        else if (type == 1)
            mag = 1.f / std::sqrt(1.f + std::pow(1.f / std::max(w, 1e-4f), 2.f * q));
        else
            mag = 1.f / (1.f + q * std::fabs(w - 1.f / std::max(w, 1e-4f)));
        y[i] = mag;
    }
    if (!miniPlot(id, size, 0, n - 1, 0, 1.15)) return;
    ImVec4 c = on ? theme::colors().gold : theme::colors().muted;
    ImPlot::SetNextLineStyle(c, 1.8f);
    ImPlot::PlotLine("##f", y, n);
    ImPlot::EndPlot();
}

void plotCurve(const char* id, const float* y, int n, ImVec2 size, float ymin, float ymax) {
    if (!miniPlot(id, size, 0, n > 1 ? n - 1 : 1, ymin, ymax)) return;
    ImPlot::SetNextLineStyle(theme::colors().gold, 1.8f);
    ImPlot::PlotLine("##c", y, n);
    ImPlot::EndPlot();
}

void plotBars(const char* id, const float* y, int n, ImVec2 size, float ymax) {
    if (!miniPlot(id, size, 0, n, 0, ymax)) return;
    ImPlot::SetNextFillStyle(theme::colors().gold, 0.9f);
    ImPlot::PlotBars("##b", y, n, 0.8);
    ImPlot::EndPlot();
}

}  // namespace synth::ui
