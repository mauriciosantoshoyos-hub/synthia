// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/param_text.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace synth {
namespace {

std::string format(const char* pattern, double v) {
    char buf[48];
    std::snprintf(buf, sizeof buf, pattern, v);
    return buf;
}

/// Put a real minus sign in front of negative numbers, and never show "-0".
std::string prettyMinus(std::string s) {
    if (s.empty() || s[0] != '-') return s;
    const std::string digits = s.substr(1);
    return digits.find_first_of("123456789") == std::string::npos ? digits : "\u2212" + digits;
}

bool unitIs(const ParamInfo& p, const char* unit) { return std::strcmp(p.unit, unit) == 0; }
bool runsBothWays(const ParamInfo& p) { return p.min < 0.f && p.max > 0.f; }

std::string signedText(const ParamInfo& p, const char* pattern, float v) {
    const std::string s = prettyMinus(format(pattern, static_cast<double>(v)));
    const bool positive = s.find_first_of("123456789") != std::string::npos && v > 0.f;
    return runsBothWays(p) && positive ? "+" + s : s;
}

std::string lowered(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

std::string replaced(std::string s, const std::string& from, const std::string& to) {
    for (std::size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += to.size()) s.replace(at, from.size(), to);
    return s;
}

}  // namespace

std::string decibelText(float db) {
    if (db <= kSilentDb) return "\u2212\u221E dB";
    return prettyMinus(format("%.1f dB", static_cast<double>(db)));
}

std::string paramText(const ParamInfo& p, float v) {
    if (p.choices) return p.choices[std::clamp(static_cast<int>(std::lround((v - p.min) / p.step)), 0, p.choiceCount - 1)];
    if (unitIs(p, "%")) return signedText(p, "%.0f%%", v * 100.f);
    if (unitIs(p, "Hz")) {
        if (v >= 9995.f) return format("%.1f kHz", static_cast<double>(v) / 1000.0);
        if (v >= 999.5f) return format("%.2f kHz", static_cast<double>(v) / 1000.0);
        return format(v < 20.f ? "%.2f Hz" : "%.0f Hz", static_cast<double>(v));
    }
    if (unitIs(p, "s")) {
        if (v >= 0.9995f) return format("%.2f s", static_cast<double>(v));
        return format(v < 0.00995f ? "%.1f ms" : "%.0f ms", static_cast<double>(v) * 1000.0);
    }
    if (unitIs(p, "dB")) return signedText(p, "%.1f dB", v);
    if (unitIs(p, ":1")) return format("%.1f:1", static_cast<double>(v));
    const std::string number = signedText(p, p.step >= 1.f ? "%.0f" : (unitIs(p, "ct") ? "%.0f" : "%.1f"), v);
    return p.unit[0] ? number + " " + p.unit : number;
}

std::optional<float> parseParamText(const ParamInfo& p, const std::string& raw, float current) {
    std::string text = lowered(raw);
    if (p.choices) {
        for (int i = 0; i < p.choiceCount; ++i)
            if (lowered(p.choices[i]) == text) return p.min + p.step * static_cast<float>(i);
    }
    text = replaced(replaced(replaced(text, "\u2212", "-"), "\u221E", "inf"), ",", ".");
    char* end = nullptr;
    const double number = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || std::isnan(number)) return std::nullopt;
    if (std::isinf(number)) return number < 0.0 && unitIs(p, "dB") ? std::optional(p.min) : std::nullopt;
    std::string suffix;
    for (const char* c = end; *c; ++c)
        if (!std::isspace(static_cast<unsigned char>(*c))) suffix += *c;

    /// Take a bare number in the unit on display if that is in range, else in the other one.
    const auto bare = [&](double shownUnit, double otherUnit) {
        const auto fits = [&](double unit) {
            const double v = number * unit;
            return v >= static_cast<double>(p.min) * 0.999 && v <= static_cast<double>(p.max) * 1.001;
        };
        return fits(shownUnit) || !fits(otherUnit) ? shownUnit : otherUnit;
    };
    double unit = 1.0;
    if (unitIs(p, "%")) unit = 0.01;
    if (unitIs(p, "Hz")) {
        const bool showsKilo = paramText(p, current).find("kHz") != std::string::npos;
        if (suffix.empty()) unit = showsKilo ? bare(1000.0, 1.0) : bare(1.0, 1000.0);
        else if (suffix[0] == 'k') unit = 1000.0;
    }
    if (unitIs(p, "s")) {
        const bool showsMs = paramText(p, current).find("ms") != std::string::npos;
        if (suffix.empty()) unit = showsMs ? bare(0.001, 1.0) : bare(1.0, 0.001);
        else if (suffix[0] == 'm') unit = 0.001;
    }
    return sanitizeParam(p, static_cast<float>(number * unit));
}

float paramToKnob(const ParamInfo& p, float v) {
    return p.curve == ParamCurve::Log ? logUnlerp(p.min, p.max, v) : clampf((v - p.min) / (p.max - p.min), 0.f, 1.f);
}
float knobToParam(const ParamInfo& p, float t) {
    return sanitizeParam(p, p.curve == ParamCurve::Log ? logLerp(p.min, p.max, t) : lerp(p.min, p.max, t));
}

std::string noteName(int n) {
    constexpr const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    n = std::clamp(n, 0, 127);
    return prettyMinus(std::to_string(n / 12 - 1)).insert(0, names[n % 12]);
}

}  // namespace synth
