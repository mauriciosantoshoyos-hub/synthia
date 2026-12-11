// SPDX-License-Identifier: GPL-3.0-or-later
#include "graphs.h"

#include "core/dsp.h"
#include "implot.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace synth::ui {

void plotWave(const char* id, const float* y, int n, ImVec2 size) {
    if (ImPlot::BeginPlot(id, size, ImPlotFlags_NoLegend | ImPlotFlags_NoMenus | ImPlotFlags_NoBoxSelect)) {
        ImPlot::SetupAxes(nullptr, nullptr, ImPlotAxisFlags_NoDecorations, ImPlotAxisFlags_NoDecorations);
        ImPlot::SetupAxesLimits(0, n > 1 ? n - 1 : 1, -1.1, 1.1, ImGuiCond_Always);
        ImPlot::PlotLine("##w", y, n);
        ImPlot::EndPlot();
    }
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
            y = 1.f - (1.f - u) * (1.f - u);  // slightly convex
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
    if (ImPlot::BeginPlot("##adsr", size, ImPlotFlags_NoLegend | ImPlotFlags_NoMenus | ImPlotFlags_NoBoxSelect)) {
        ImPlot::SetupAxes(nullptr, nullptr, ImPlotAxisFlags_NoDecorations, ImPlotAxisFlags_NoDecorations);
        ImPlot::SetupAxesLimits(0, total, 0, 1.05, ImGuiCond_Always);
        ImPlot::PlotLine("##e", xs.data(), ys.data(), n);
        ImPlot::EndPlot();
    }
}

void plotScope(const float* y, int n, ImVec2 size) { plotWave("##scope", y, n, size); }

void plotSpectrum(const float* y, int n, ImVec2 size) {
    const int bins = 64;
    std::vector<float> mag(bins, 0.f);
    if (n > 0) {
        for (int k = 0; k < bins; ++k) {
            float re = 0.f, im = 0.f;
            const float w = 6.28318530718f * static_cast<float>(k) / static_cast<float>(n);
            for (int i = 0; i < n; ++i) {
                const float a = w * static_cast<float>(i);
                re += y[i] * std::cos(a);
                im -= y[i] * std::sin(a);
            }
            mag[static_cast<size_t>(k)] = std::sqrt(re * re + im * im) / static_cast<float>(n);
        }
    }
    if (ImPlot::BeginPlot("##spec", size, ImPlotFlags_NoLegend | ImPlotFlags_NoMenus | ImPlotFlags_NoBoxSelect)) {
        ImPlot::SetupAxes(nullptr, nullptr, ImPlotAxisFlags_NoDecorations, ImPlotAxisFlags_NoDecorations);
        ImPlot::SetupAxesLimits(0, bins, 0, 0.5, ImGuiCond_Always);
        ImPlot::PlotBars("##b", mag.data(), bins);
        ImPlot::EndPlot();
    }
}

void levelMeter(float peakDb, ImVec2 size) {
    const float t = clampf((peakDb + 60.f) / 66.f, 0.f, 1.f);
    ImGui::ProgressBar(t, size, "");
    ImGui::SameLine();
    ImGui::Text("%.1f dB", static_cast<double>(peakDb));
}

}  // namespace synth::ui
