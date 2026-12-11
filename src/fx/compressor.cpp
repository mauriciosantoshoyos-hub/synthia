// SPDX-License-Identifier: GPL-3.0-or-later
#include "compressor.h"
#include <cmath>
namespace synth {
namespace {
const ParamInfo kComp[] = {
    {"comp.on","On",0,1,0,"",ParamCurve::Linear,false},
    {"comp.th","Thresh",-60,0,-18,"dB",ParamCurve::Linear,true},
    {"comp.ratio","Ratio",1,20,4,"",ParamCurve::Log,true},
    {"comp.atk","Attack",0.0001f,0.1f,0.01f,"s",ParamCurve::Log,true},
    {"comp.rel","Release",0.01f,1.f,0.12f,"s",ParamCurve::Log,true},
    {"comp.knee","Knee",0,12,6,"dB",ParamCurve::Linear,true},
    {"comp.makeup","Makeup",0,24,0,"dB",ParamCurve::Linear,true},
};
const ParamInfo kEq[] = {
    {"eq.on","On",0,1,0,"",ParamCurve::Linear,false},
    {"eq.lof","Low F",20,500,120,"Hz",ParamCurve::Log,true},
    {"eq.log","Low G",-12,12,0,"dB",ParamCurve::Linear,true},
    {"eq.midf","Mid F",100,10000,1200,"Hz",ParamCurve::Log,true},
    {"eq.midg","Mid G",-12,12,0,"dB",ParamCurve::Linear,true},
    {"eq.midq","Mid Q",0.3f,10,1.4f,"",ParamCurve::Log,true},
    {"eq.hif","High F",1000,20000,8000,"Hz",ParamCurve::Log,true},
    {"eq.hig","High G",-12,12,0,"dB",ParamCurve::Linear,true},
};
}  // namespace

void CompressorFx::prepare(float sr, int) { sr_ = sr; reset(); }
void CompressorFx::reset() { env_ = 0; }
void CompressorFx::process(float* l, float* r, int n, const Context&) {
    if (!on()) return;
    const float atk = 1.f - std::exp(-1.f / (atk_ * sr_));
    const float rel = 1.f - std::exp(-1.f / (rel_ * sr_));
    const float th = dbToLin(thresh_);
    const float makeup = dbToLin(makeup_);
    for (int i = 0; i < n; ++i) {
        const float peak = std::max(std::fabs(l[i]), std::fabs(r[i]));
        env_ += (peak > env_ ? atk : rel) * (peak - env_);
        float g = 1.f;
        if (env_ > th && th > 0.f) {
            const float over = env_ / th;
            g = std::pow(over, (1.f / ratio_) - 1.f);
        }
        l[i] *= g * makeup;
        r[i] *= g * makeup;
    }
}
const ParamInfo* CompressorFx::paramTable(int& c) const { c = PCount; return kComp; }
void CompressorFx::setParam(int i, float v) {
    switch (i) {
        case POn: on_ = v>=0.5f; break;
        case PThresh: thresh_ = clampf(v,-60,0); break;
        case PRatio: ratio_ = clampf(v,1,20); break;
        case PAttack: atk_ = clampf(v,0.0001f,0.1f); break;
        case PRelease: rel_ = clampf(v,0.01f,1.f); break;
        case PKnee: knee_ = clampf(v,0,12); break;
        case PMakeup: makeup_ = clampf(v,0,24); break;
        default: break;
    }
}
float CompressorFx::param(int i) const {
    switch (i) {
        case POn: return on_; case PThresh: return thresh_; case PRatio: return ratio_;
        case PAttack: return atk_; case PRelease: return rel_; case PKnee: return knee_;
        case PMakeup: return makeup_; default: return 0;
    }
}

void EqFx::prepare(float sr, int) { sr_ = sr; design(); reset(); }
void EqFx::reset() { lo_.reset(); mid_.reset(); hi_.reset(); }
void EqFx::design() {
    auto lowshelf = [&](Bq& b, float f, float gdb) {
        const float A = std::pow(10.f, gdb/40.f);
        const float w = 6.2831853f * f / sr_;
        const float c = std::cos(w), s = std::sin(w);
        const float beta = std::sqrt(A) * s;
        const float a0 = (A+1) + (A-1)*c + beta;
        b.b0 = (A*((A+1) - (A-1)*c + beta)) / a0;
        b.b1 = (2*A*((A-1) - (A+1)*c)) / a0;
        b.b2 = (A*((A+1) - (A-1)*c - beta)) / a0;
        b.a1 = (-2*((A-1) + (A+1)*c)) / a0;
        b.a2 = ((A+1) + (A-1)*c - beta) / a0;
    };
    auto highshelf = [&](Bq& b, float f, float gdb) {
        const float A = std::pow(10.f, gdb/40.f);
        const float w = 6.2831853f * f / sr_;
        const float c = std::cos(w), s = std::sin(w);
        const float beta = std::sqrt(A) * s;
        const float a0 = (A+1) - (A-1)*c + beta;
        b.b0 = (A*((A+1) + (A-1)*c + beta)) / a0;
        b.b1 = (-2*A*((A-1) + (A+1)*c)) / a0;
        b.b2 = (A*((A+1) + (A-1)*c - beta)) / a0;
        b.a1 = (2*((A-1) - (A+1)*c)) / a0;
        b.a2 = ((A+1) - (A-1)*c - beta) / a0;
    };
    auto peak = [&](Bq& b, float f, float gdb, float q) {
        const float A = std::pow(10.f, gdb/40.f);
        const float w = 6.2831853f * f / sr_;
        const float c = std::cos(w), s = std::sin(w);
        const float alpha = s / (2.f * q);
        const float a0 = 1 + alpha/A;
        b.b0 = (1 + alpha*A) / a0;
        b.b1 = (-2*c) / a0;
        b.b2 = (1 - alpha*A) / a0;
        b.a1 = (-2*c) / a0;
        b.a2 = (1 - alpha/A) / a0;
    };
    lowshelf(lo_, loF_, loG_);
    peak(mid_, midF_, midG_, midQ_);
    highshelf(hi_, hiF_, hiG_);
}
void EqFx::process(float* l, float* r, int n, const Context&) {
    if (!on()) return;
    for (int i = 0; i < n; ++i) {
        float xl = l[i], xr = r[i];
        xl = lo_.tick(xl, lo_.z1l, lo_.z2l); xr = lo_.tick(xr, lo_.z1r, lo_.z2r);
        xl = mid_.tick(xl, mid_.z1l, mid_.z2l); xr = mid_.tick(xr, mid_.z1r, mid_.z2r);
        xl = hi_.tick(xl, hi_.z1l, hi_.z2l); xr = hi_.tick(xr, hi_.z1r, hi_.z2r);
        l[i] = xl; r[i] = xr;
    }
}
const ParamInfo* EqFx::paramTable(int& c) const { c = PCount; return kEq; }
void EqFx::setParam(int i, float v) {
    switch (i) {
        case POn: on_ = v>=0.5f; break;
        case PLoF: loF_ = clampf(v,20,500); break;
        case PLoG: loG_ = clampf(v,-12,12); break;
        case PMidF: midF_ = clampf(v,100,10000); break;
        case PMidG: midG_ = clampf(v,-12,12); break;
        case PMidQ: midQ_ = clampf(v,0.3f,10); break;
        case PHiF: hiF_ = clampf(v,1000,20000); break;
        case PHiG: hiG_ = clampf(v,-12,12); break;
        default: break;
    }
    design();
}
float EqFx::param(int i) const {
    switch (i) {
        case POn: return on_; case PLoF: return loF_; case PLoG: return loG_;
        case PMidF: return midF_; case PMidG: return midG_; case PMidQ: return midQ_;
        case PHiF: return hiF_; case PHiG: return hiG_; default: return 0;
    }
}
}  // namespace synth
