// SPDX-License-Identifier: GPL-3.0-or-later
#include "svf_filter.h"

#include "core/dsp.h"

#include <cmath>

namespace synth {

namespace {
const ParamInfo kFiltParams[] = {
    {"lp.on", "LP", 0.f, 1.f, 1.f, "", ParamCurve::Linear, false},
    {"lp.cutoff", "LP cutoff", 20.f, 20000.f, 2400.f, "Hz", ParamCurve::Log, true},
    {"lp.res", "LP res", 0.f, 1.f, 0.3f, "%", ParamCurve::Linear, true},
    {"hp.on", "HP", 0.f, 1.f, 0.f, "", ParamCurve::Linear, false},
    {"hp.cutoff", "HP cutoff", 20.f, 20000.f, 80.f, "Hz", ParamCurve::Log, true},
    {"hp.res", "HP res", 0.f, 1.f, 0.f, "%", ParamCurve::Linear, true},
    {"bp.on", "BP", 0.f, 1.f, 0.f, "", ParamCurve::Linear, false},
    {"bp.cutoff", "BP cutoff", 20.f, 20000.f, 1000.f, "Hz", ParamCurve::Log, true},
    {"bp.res", "BP res", 0.f, 1.f, 0.2f, "%", ParamCurve::Linear, true},
    {"filt.vel", "Vel", 0.f, 4.f, 0.f, "oct", ParamCurve::Linear, true},
};

float resToK(float res01) {
    const float q = 0.5f + res01 * 19.5f;  // 0.5 .. 20
    return 1.f / q;
}

float cutoffG(float hz, float sr) {
    hz = clampf(hz, 20.f, sr * 0.45f);
    return std::tan(3.14159265358979323846f * hz / sr);
}
}  // namespace

void FilterBank::Svf::tick(float x, float g, float k, float& lp, float& bp, float& hp) {
    const float a1 = 1.f / (1.f + g * (g + k));
    const float a2 = g * a1;
    const float a3 = g * a2;
    const float v3 = x - ic2;
    const float v1 = a1 * ic1 + a2 * v3;
    const float v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2.f * v1 - ic1;
    ic2 = 2.f * v2 - ic2;
    lp = v2;
    bp = v1;
    hp = x - k * v1 - v2;
}

void FilterBank::prepare(float sampleRate, int /*maxBlock*/) {
    sr_ = sampleRate;
    lpCutS_.prepare(sampleRate, 5.f);
    hpCutS_.prepare(sampleRate, 5.f);
    bpCutS_.prepare(sampleRate, 5.f);
    reset();
}

void FilterBank::reset() {
    lp_.reset();
    hp_.reset();
    bp_.reset();
    lpCutS_.snap(lpCut_);
    hpCutS_.snap(hpCut_);
    bpCutS_.snap(bpCut_);
    mod_ = nullptr;
    modN_ = 0;
}

void FilterBank::process(AudioBlock& io, const Context& /*ctx*/) {
    float* x = io.mono();
    if (!x) return;
    const bool lpOn = lpOn_ >= 0.5f;
    const bool hpOn = hpOn_ >= 0.5f;
    const bool bpOn = bpOn_ >= 0.5f;
    const int nOn = (lpOn ? 1 : 0) + (hpOn ? 1 : 0) + (bpOn ? 1 : 0);
    if (nOn == 0) return;

    lpCutS_.set(lpCut_);
    hpCutS_.set(hpCut_);
    bpCutS_.set(bpCut_);
    const float scale = 1.f / static_cast<float>(nOn);
    const float kLp = resToK(lpRes_);
    const float kHp = resToK(hpRes_);
    const float kBp = resToK(bpRes_);

    for (int i = 0; i < io.numFrames; ++i) {
        const float oct = velOct_ * velToCut_ + ((mod_ && i < modN_) ? mod_[i] : 0.f);
        const float mul = std::pow(2.f, oct);
        float sum = 0.f;
        float lp, bp, hp;
        if (lpOn) {
            const float g = cutoffG(lpCutS_.next() * mul, sr_);
            lp_.tick(x[i], g, kLp, lp, bp, hp);
            sum += lp;
        } else {
            lpCutS_.next();
        }
        if (hpOn) {
            const float g = cutoffG(hpCutS_.next() * mul, sr_);
            hp_.tick(x[i], g, kHp, lp, bp, hp);
            sum += hp;
        } else {
            hpCutS_.next();
        }
        if (bpOn) {
            const float g = cutoffG(bpCutS_.next() * mul, sr_);
            bp_.tick(x[i], g, kBp, lp, bp, hp);
            sum += bp;
        } else {
            bpCutS_.next();
        }
        x[i] = sum * scale;
    }
}

const ParamInfo* FilterBank::paramTable(int& count) const {
    count = PCount;
    return kFiltParams;
}

void FilterBank::setParam(int index, float value) {
    switch (index) {
        case PLpOn:
            lpOn_ = value >= 0.5f ? 1.f : 0.f;
            break;
        case PLpCut:
            lpCut_ = clampf(value, 20.f, 20000.f);
            break;
        case PLpRes:
            lpRes_ = clampf(value, 0.f, 1.f);
            break;
        case PHpOn:
            hpOn_ = value >= 0.5f ? 1.f : 0.f;
            break;
        case PHpCut:
            hpCut_ = clampf(value, 20.f, 20000.f);
            break;
        case PHpRes:
            hpRes_ = clampf(value, 0.f, 1.f);
            break;
        case PBpOn:
            bpOn_ = value >= 0.5f ? 1.f : 0.f;
            break;
        case PBpCut:
            bpCut_ = clampf(value, 20.f, 20000.f);
            break;
        case PBpRes:
            bpRes_ = clampf(value, 0.f, 1.f);
            break;
        case PVelOct:
            velToCut_ = clampf(value, 0.f, 4.f);
            break;
        default:
            break;
    }
}

float FilterBank::param(int index) const {
    switch (index) {
        case PLpOn:
            return lpOn_;
        case PLpCut:
            return lpCut_;
        case PLpRes:
            return lpRes_;
        case PHpOn:
            return hpOn_;
        case PHpCut:
            return hpCut_;
        case PHpRes:
            return hpRes_;
        case PBpOn:
            return bpOn_;
        case PBpCut:
            return bpCut_;
        case PBpRes:
            return bpRes_;
        case PVelOct:
            return velToCut_;
        default:
            return 0.f;
    }
}

}  // namespace synth
