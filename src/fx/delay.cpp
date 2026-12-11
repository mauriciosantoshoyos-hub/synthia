// SPDX-License-Identifier: GPL-3.0-or-later
#include "delay.h"
#include <algorithm>
#include <cmath>
namespace synth {
namespace {
const ParamInfo kDl[] = {
    {"dl.on","On",0,1,0,"",ParamCurve::Linear,false},
    {"dl.time","Time",0.001f,2,0.375f,"s",ParamCurve::Log,true},
    {"dl.fb","Feedb",0,0.95f,0.35f,"%",ParamCurve::Linear,true},
    {"dl.tone","Tone",500,20000,6000,"Hz",ParamCurve::Log,true},
    {"dl.ping","Ping",0,1,0,"",ParamCurve::Linear,false},
    {"dl.mix","Mix",0,1,0.25f,"%",ParamCurve::Linear,true},
};
const ParamInfo kRv[] = {
    {"rv.on","On",0,1,0,"",ParamCurve::Linear,false},
    {"rv.type","Type",0,2,0,"",ParamCurve::Linear,false},
    {"rv.size","Size",0,1,0.7f,"%",ParamCurve::Linear,true},
    {"rv.decay","Decay",0.1f,20,2.4f,"s",ParamCurve::Log,true},
    {"rv.damp","Damp",0,1,0.25f,"%",ParamCurve::Linear,true},
    {"rv.pre","Pre-dly",0,0.2f,0.02f,"s",ParamCurve::Linear,true},
    {"rv.mix","Mix",0,1,0.25f,"%",ParamCurve::Linear,true},
};
}  // namespace

void DelayFx::prepare(float sr, int) {
    sr_ = sr; cap_ = static_cast<int>(sr * 2.f) + 8;
    bufL_.assign(static_cast<size_t>(cap_), 0); bufR_.assign(static_cast<size_t>(cap_), 0); reset();
}
void DelayFx::reset() {
    std::fill(bufL_.begin(), bufL_.end(), 0.f); std::fill(bufR_.begin(), bufR_.end(), 0.f);
    w_ = 0; lpL_ = lpR_ = tail_ = 0;
}
void DelayFx::process(float* l, float* r, int n, const Context&) {
    if (!on() && !hasTail()) return;
    const int dt = std::clamp(static_cast<int>(time_ * sr_), 1, cap_ - 1);
    const float g = 1.f - std::exp(-6.2831853f * tone_ / sr_);
    const bool ping = ping_ >= 0.5f;
    const float wet = on() ? mix_ : mix_;
    float energy = 0;
    for (int i = 0; i < n; ++i) {
        const int ridx = (w_ - dt + cap_) % cap_;
        float dl = bufL_[static_cast<size_t>(ridx)];
        float dr = bufR_[static_cast<size_t>(ridx)];
        lpL_ += g * (dl - lpL_); lpR_ += g * (dr - lpR_);
        float inL = on() ? l[i] : 0.f, inR = on() ? r[i] : 0.f;
        if (ping) {
            bufL_[static_cast<size_t>(w_)] = inL + lpR_ * fb_;
            bufR_[static_cast<size_t>(w_)] = inR + lpL_ * fb_;
        } else {
            bufL_[static_cast<size_t>(w_)] = inL + lpL_ * fb_;
            bufR_[static_cast<size_t>(w_)] = inR + lpR_ * fb_;
        }
        l[i] = lerp(l[i], lpL_, wet);
        r[i] = lerp(r[i], lpR_, wet);
        energy += std::fabs(lpL_) + std::fabs(lpR_);
        w_ = (w_ + 1) % cap_;
    }
    tail_ = energy / static_cast<float>(n);
}

const ParamInfo* DelayFx::paramTable(int& c) const { c = PCount; return kDl; }
void DelayFx::setParam(int i, float v) {
    switch (i) {
        case POn: on_=v>=0.5f; break; case PTime: time_=clampf(v,0.001f,2); break;
        case PFb: fb_=clampf(v,0,0.95f); break; case PTone: tone_=clampf(v,500,20000); break;
        case PPing: ping_=v>=0.5f; break; case PMix: mix_=clampf(v,0,1); break; default: break;
    }
}
float DelayFx::param(int i) const {
    switch(i){case POn:return on_;case PTime:return time_;case PFb:return fb_;case PTone:return tone_;
        case PPing:return ping_;case PMix:return mix_;default:return 0;}
}

void ReverbFx::prepare(float sr, int) {
    sr_ = sr;
    const int cL[] = {1116,1188,1277,1356,1422,1491,1557,1617};
    const int cR[] = {1139,1211,1300,1379,1445,1514,1580,1640};
    const int aL[] = {556,441,341,225};
    const int aR[] = {579,464,364,248};
    auto alloc = [&](auto& c, const int* sz, int n) {
        for (int i = 0; i < n; ++i) c[i].b.assign(static_cast<size_t>(std::max(8, static_cast<int>(sz[i] * sr / 44100.f))), 0.f);
    };
    alloc(combL_, cL, 8); alloc(combR_, cR, 8); alloc(apL_, aL, 4); alloc(apR_, aR, 4);
    pre_.assign(static_cast<size_t>(sr * 0.2f) + 8, 0.f);
    reset();
}
void ReverbFx::reset() {
    auto z = [](auto& a, int n) { for (int i=0;i<n;++i) { std::fill(a[i].b.begin(), a[i].b.end(), 0.f); a[i].w=0; } };
    z(combL_,8); z(combR_,8); z(apL_,4); z(apR_,4);
    std::fill(pre_.begin(), pre_.end(), 0.f); preW_=0; tail_=0;
}
void ReverbFx::process(float* l, float* r, int n, const Context&) {
    if (!on() && !hasTail()) return;
    const float fb = std::pow(0.001f, 1.f / std::max(0.1f, decay_ * sr_ / 1116.f));
    const int preN = std::clamp(static_cast<int>(preMs_ * sr_), 1, static_cast<int>(pre_.size())-1);
    float energy = 0;
    for (int i = 0; i < n; ++i) {
        const float in = 0.5f * ((on() ? l[i] : 0.f) + (on() ? r[i] : 0.f));
        pre_[static_cast<size_t>(preW_)] = in;
        const float pred = pre_[static_cast<size_t>((preW_ - preN + static_cast<int>(pre_.size())) % static_cast<int>(pre_.size()))];
        preW_ = (preW_ + 1) % static_cast<int>(pre_.size());
        float sl = 0, sR = 0;
        for (int c = 0; c < 8; ++c) {
            sl += combL_[c].tick(pred, fb * (0.7f + 0.3f * size_), damp_);
            sR += combR_[c].tick(pred, fb * (0.7f + 0.3f * size_), damp_);
        }
        sl *= 0.125f; sR *= 0.125f;
        for (int a = 0; a < 4; ++a) { sl = apL_[a].tick(sl); sR = apR_[a].tick(sR); }
        l[i] = lerp(l[i], sl, mix_);
        r[i] = lerp(r[i], sR, mix_);
        energy += std::fabs(sl) + std::fabs(sR);
    }
    tail_ = energy / static_cast<float>(n);
}
const ParamInfo* ReverbFx::paramTable(int& c) const { c = PCount; return kRv; }
void ReverbFx::setParam(int i, float v) {
    switch (i) {
        case POn: on_=v>=0.5f; break; case PType: type_=clampf(v,0,2); break;
        case PSize: size_=clampf(v,0,1); break; case PDecay: decay_=clampf(v,0.1f,20); break;
        case PDamp: damp_=clampf(v,0,1); break; case PPredelay: preMs_=clampf(v,0,0.2f); break;
        case PMix: mix_=clampf(v,0,1); break; default: break;
    }
}
float ReverbFx::param(int i) const {
    switch(i){case POn:return on_;case PType:return type_;case PSize:return size_;case PDecay:return decay_;
        case PDamp:return damp_;case PPredelay:return preMs_;case PMix:return mix_;default:return 0;}
}
}  // namespace synth
