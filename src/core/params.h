// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/dsp.h"
#include "core/shared.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <span>

namespace synth {

enum class ParamCurve { Linear, Log, Db };

/// @brief Everything the panel, presets and plugin need to know about one parameter.
struct ParamInfo {
    const char* id = "";
    const char* name = "";
    float min = 0.f;
    float max = 1.f;
    float defaultValue = 0.f;
    const char* unit = "";
    ParamCurve curve = ParamCurve::Linear;
    bool automatable = true;
    /// Distance between allowed values; 0 means continuous.
    float step = 0.f;
    /// Names of the allowed values, starting at `min` and `step` apart. Null for knobs.
    const char* const* choices = nullptr;
    int choiceCount = 0;
};

/// @brief Return `v` moved to the nearest value that `p` allows. A non-finite value gives the default.
inline float sanitizeParam(const ParamInfo& p, float v) {
    if (!std::isfinite(v)) return p.defaultValue;
    const float stepped = p.step > 0.f ? p.min + std::round((v - p.min) / p.step) * p.step : v;
    return clampf(stepped, p.min, p.max);
}

/// @brief A named set of parameters that any thread may read or write.
///
/// The table is the single source for ranges and defaults, so a module can't disagree with it.
class ParamOwner {
public:
    static constexpr int kMaxParams = 12;

    /// @param table Must outlive the owner, and hold at most kMaxParams entries.
    explicit ParamOwner(std::span<const ParamInfo> table)
        : table_(table.data()), count_(static_cast<int>(table.size())) {
        assert(count_ > 0 && count_ <= kMaxParams);
        resetParams();
    }

    int paramCount() const { return count_; }
    const ParamInfo& paramInfo(int i) const { return table_[clampIndex(i)]; }
    float param(int i) const { return values_[clampIndex(i)].get(); }
    bool flag(int i) const { return param(i) >= 0.5f; }
    int choice(int i) const { return static_cast<int>(std::lround(param(i))); }

    /// @brief Set parameter `i` to the nearest allowed value. Unknown indexes are ignored.
    void setParam(int i, float v) {
        if (i < 0 || i >= count_) return;
        values_[static_cast<std::size_t>(i)] = sanitizeParam(table_[i], v);
    }
    void resetParams() {
        for (int i = 0; i < count_; ++i) setParam(i, table_[i].defaultValue);
    }

    /// @brief Take over every value of an owner with the same table.
    void copyParams(const ParamOwner& from) {
        for (int i = 0; i < std::min(count_, from.count_); ++i)
            values_[static_cast<std::size_t>(i)] = from.values_[static_cast<std::size_t>(i)].get();
    }

private:
    std::size_t clampIndex(int i) const {
        return static_cast<std::size_t>(i < 0 ? 0 : (i >= count_ ? count_ - 1 : i));
    }
    const ParamInfo* table_;
    int count_;
    std::array<Shared<float>, kMaxParams> values_{};
};

}  // namespace synth
