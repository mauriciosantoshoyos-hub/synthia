// SPDX-License-Identifier: GPL-3.0-or-later
#include "modulation.h"
#include <algorithm>
#include <cmath>
namespace synth {
namespace {
const ParamInfo kCh[] = {
    {"ch.on","On",0,1,0,"",ParamCurve::Linear,false},
    {"ch.rate","Rate",0.1f,5,0.8f,"Hz",ParamCurve::Log,true},
    {"ch.depth","Depth",0,1,0.45f,"%",ParamCurve::Linear,true},
    {"ch.mix","Mix",0,1,0.35f,"%",ParamCurve::Linear,true},
};
const ParamInfo kFl[] = {
    {"fl.on","On",0,1,0,"",ParamCurve::Linear,false},
    {"fl.rate","Rate",0.05f,5,0.2f,"Hz",ParamCurve::Log,true},
    {"fl.depth","Depth",0,1,0.4f,"%",ParamCurve::Linear,true},
    {"fl.fb","Feedb",-0.95f,0.95f,0.3f,"%",ParamCurve::Linear,true},
    {"fl.mix","Mix",0,1,0.5f,"%",ParamCurve::Linear,true},
};
const ParamInfo kPh[] = {
    {"ph.on","On",0,1,0,"",ParamCurve::Linear,false},
    {"ph.st","Stages",4,12,4,"",ParamCurve::Linear,false},
    {"ph.rate","Rate",0.05f,5,0.4f,"Hz",ParamCurve::Log,true},
    {"ph.depth","Depth",0,1,0.5f,"%",ParamCurve::Linear,true},
    {"ph.fb","Feedb",0,0.95f,0.3f,"%",ParamCurve::Linear,true},
    {"ph.mix","Mix",0,1,0.5f,"%",ParamCurve::Linear,true},
};
const ParamInfo kTr[] = {
    {"tr.on","On",0,1,0,"",ParamCurve::Linear,false},
    {"tr.shape","Shape",0,1,0,"",ParamCurve::Linear,false},
    {"tr.rate","Rate",1,20,4,"Hz",ParamCurve::Log,true},
    {"tr.depth","Depth",0,1,0.5f,"%",ParamCurve::Linear,true},
};
float delayAt(const std::vector<float>& b, int w, int cap, float samples) {
    float rd = static_cast<float>(w) - samples;
    while (rd < 0) rd += static_cast<float>(cap);
    const int i0 = static_cast<int>(rd) % cap;
    const int i1 = (i0 + 1) % cap;
    const float f = rd - std::floor(rd);
    return lerp(b[static_cast<size_t>(i0)], b[static_cast<size_t>(i1)], f);
}
}  // namespace

void ChorusFx::prepare(float sr, int) {
    sr_ = sr; cap_ = static_cast<int>(sr * 0.04f) + 8;
    bufL_.assign(static_cast<size_t>(cap_), 0); bufR_.assign(static_cast<size_t>(cap_), 0); reset();
}
void ChorusFx::reset() { std::fill(bufL_.begin(), bufL_.end(), 0.f); std::fill(bufR_.begin(), bufR_.end(), 0.f); w_ = 0; ph_ = 0; }
void ChorusFx::process(float* l, float* r, int n, const Context&) {
    if (!on() || cap_ < 8) return;
    const float base = 0.015f * sr_;
    const float dep = depth_ * 0.010f * sr_;
    mix_ = param(PMix);
    for (int i = 0; i < n; ++i) {
        const float mL = std::sin(6.2831853f * ph_);
        const float mR = std::sin(6.2831853f * ph_ + 1.5708f);
        bufL_[static_cast<size_t>(w_)] = l[i];
        bufR_[static_cast<size_t>(w_)] = r[i];
        const float wl = delayAt(bufL_, w_, cap_, base + dep * mL);
        const float wr = delayAt(bufR_, w_, cap_, base + dep * mR);
        l[i] = lerp(l[i], wl, mix_);
        r[i] = lerp(r[i], wr, mix_);
        w_ = (w_ + 1) % cap_;
        ph_ = wrap01(ph_ + rate_ / sr_);
    }
}
const ParamInfo* ChorusFx::paramTable(int& c) const { c = PCount; return kCh; }
void ChorusFx::setParam(int i, float v) {
    if (i==POn) on_=v>=0.5f; else if (i==PRate) rate_=clampf(v,0.1f,5); else if (i==PDepth) depth_=clampf(v,0,1); else if (i==PMix) mix_=clampf(v,0,1);
}
float ChorusFx::param(int i) const {
    switch(i){case POn:return on_;case PRate:return rate_;case PDepth:return depth_;case PMix:return mix_;default:return 0;}
}

void FlangerFx::prepare(float sr, int) {
    sr_ = sr; cap_ = static_cast<int>(sr * 0.02f) + 8;
    bufL_.assign(static_cast<size_t>(cap_), 0); bufR_.assign(static_cast<size_t>(cap_), 0); reset();
}
void FlangerFx::reset() { std::fill(bufL_.begin(), bufL_.end(), 0.f); std::fill(bufR_.begin(), bufR_.end(), 0.f); w_ = 0; ph_ = 0; }
void FlangerFx::process(float* l, float* r, int n, const Context&) {
    if (!on() || cap_ < 8) return;
    const float dep = depth_ * 0.005f * sr_;
    for (int i = 0; i < n; ++i) {
        const float mL = 0.5f + 0.5f * std::sin(6.2831853f * ph_);
        const float mR = 0.5f + 0.5f * std::sin(6.2831853f * ph_ + 1.5708f);
        const float wl = delayAt(bufL_, w_, cap_, 1.f + dep * mL);
        const float wr = delayAt(bufR_, w_, cap_, 1.f + dep * mR);
        const float ol = l[i] + wl * fb_, or_ = r[i] + wr * fb_;
        bufL_[static_cast<size_t>(w_)] = ol;
        bufR_[static_cast<size_t>(w_)] = or_;
        l[i] = lerp(l[i], wl, mix_);
        r[i] = lerp(r[i], wr, mix_);
        w_ = (w_ + 1) % cap_;
        ph_ = wrap01(ph_ + rate_ / sr_);
    }
}
const ParamInfo* FlangerFx::paramTable(int& c) const { c = PCount; return kFl; }
void FlangerFx::setParam(int i, float v) {
    if (i==POn) on_=v>=0.5f; else if (i==PRate) rate_=clampf(v,0.05f,5); else if (i==PDepth) depth_=clampf(v,0,1);
    else if (i==PFb) fb_=clampf(v,-0.95f,0.95f); else if (i==PMix) mix_=clampf(v,0,1);
}
float FlangerFx::param(int i) const {
    switch(i){case POn:return on_;case PRate:return rate_;case PDepth:return depth_;case PFb:return fb_;case PMix:return mix_;default:return 0;}
}

void PhaserFx::prepare(float sr, int) { sr_ = sr; reset(); }
void PhaserFx::reset() { for (auto& z: zL_) z=0; for (auto& z: zR_) z=0; ph_=0; fbL_=fbR_=0; }
void PhaserFx::process(float* l, float* r, int n, const Context&) {
    if (!on()) return;
    const int stages = (stages_ < 8 ? 4 : (stages_ < 12 ? 8 : 12));
    for (int i = 0; i < n; ++i) {
        const float sweep = 0.5f + 0.5f * std::sin(6.2831853f * ph_);
        const float fc = 200.f * std::pow(8.f, sweep * depth_);
        const float w = std::tan(3.14159265f * fc / sr_);
        const float a = (w - 1.f) / (w + 1.f);
        float xl = l[i] + fbL_ * fb_, xr = r[i] + fbR_ * fb_;
        for (int s = 0; s < stages; ++s) {
            const float yl = -xl + zL_[s];
            zL_[s] = xl + a * yl;
            xl = yl * a + (s ? 0 : 0);
            xl = yl;
            const float yr = -xr + zR_[s];
            zR_[s] = xr + a * yr;
            xr = yr;
        }
        fbL_ = xl; fbR_ = xr;
        l[i] = lerp(l[i], xl, mix_);
        r[i] = lerp(r[i], xr, mix_);
        ph_ = wrap01(ph_ + rate_ / sr_);
    }
}
const ParamInfo* PhaserFx::paramTable(int& c) const { c = PCount; return kPh; }
void PhaserFx::setParam(int i, float v) {
    if (i==POn) on_=v>=0.5f; else if (i==PStages) stages_=clampf(v,4,12); else if (i==PRate) rate_=clampf(v,0.05f,5);
    else if (i==PDepth) depth_=clampf(v,0,1); else if (i==PFb) fb_=clampf(v,0,0.95f); else if (i==PMix) mix_=clampf(v,0,1);
}
float PhaserFx::param(int i) const {
    switch(i){case POn:return on_;case PStages:return stages_;case PRate:return rate_;case PDepth:return depth_;case PFb:return fb_;case PMix:return mix_;default:return 0;}
}

void TremoloFx::prepare(float sr, int) { sr_ = sr; reset(); }
void TremoloFx::reset() { ph_ = 0; }
void TremoloFx::process(float* l, float* r, int n, const Context&) {
    if (!on()) return;
    for (int i = 0; i < n; ++i) {
        float s = (shape_ < 0.5f) ? 0.5f + 0.5f * std::sin(6.2831853f * ph_) : (ph_ < 0.5f ? 1.f : 0.f);
        const float g = 1.f - depth_ + depth_ * s;
        l[i] *= g; r[i] *= g;
        ph_ = wrap01(ph_ + rate_ / sr_);
    }
}
const ParamInfo* TremoloFx::paramTable(int& c) const { c = PCount; return kTr; }
void TremoloFx::setParam(int i, float v) {
    if (i==POn) on_=v>=0.5f; else if (i==PShape) shape_=clampf(v,0,1); else if (i==PRate) rate_=clampf(v,1,20); else if (i==PDepth) depth_=clampf(v,0,1);
}
float TremoloFx::param(int i) const {
    switch(i){case POn:return on_;case PShape:return shape_;case PRate:return rate_;case PDepth:return depth_;default:return 0;}
}
}  // namespace synth
