// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/context.h"
#include "core/dsp.h"
#include "engine/midi_event.h"
#include "modules/amp.h"
#include "modules/envelope.h"
#include "modules/lfo.h"
#include "modules/mixer.h"
#include "modules/noise.h"
#include "modules/oscillator.h"
#include "modules/svf_filter.h"
#include "fx/compressor.h"
#include "fx/delay.h"
#include "fx/distortion.h"
#include "fx/modulation.h"
#include "notes/arpeggiator.h"
#include "notes/clock.h"
#include "notes/sequencer.h"

#include <array>
#include <cstdint>

namespace synth {

constexpr int kMaxBlock = 1024;

class Voice {
public:
    Voice() : lfo1_(0.f, 1200.f, 10.f, "ct"), lfo2_(0.f, 4.f, 0.f, "oct") {}

    void prepare(float sampleRate, int maxBlock);
    void reset();
    void process(float* left, float* right, int frames, const Context& ctx);
    void handleMidi(const MidiEvent& ev);

    Oscillator& osc() { return osc_; }
    Noise& noise() { return noise_; }
    Mixer& mix() { return mix_; }
    FilterBank& filters() { return filters_; }
    Envelope& env() { return env_; }
    Amp& amp() { return amp_; }
    Lfo& lfo1() { return lfo1_; }
    Lfo& lfo2() { return lfo2_; }
    DistortionFx& dist() { return dist_; }
    BitcrusherFx& crush() { return crush_; }
    CompressorFx& comp() { return comp_; }
    EqFx& eq() { return eq_; }
    ChorusFx& chorus() { return chorus_; }
    FlangerFx& flanger() { return flanger_; }
    PhaserFx& phaser() { return phaser_; }
    TremoloFx& tremolo() { return tremolo_; }
    DelayFx& delay() { return delay_; }
    ReverbFx& reverb() { return reverb_; }
    Arpeggiator& arp() { return arp_; }
    Sequencer& seq() { return seq_; }
    void setLegato(bool v) { legato_ = v; }
    bool legato() const { return legato_; }
    void setGlide(float sec) { glideSec_ = clampf(sec, 0.f, 2.f); }
    float glideSec() const { return glideSec_; }

    bool active() const { return env_.active(); }
    float peak() const { return peak_; }
    void setBendRange(float semis) { bendRange_ = clampf(semis, 0.f, 12.f); }
    float bendRange() const { return bendRange_; }
    void setModWheel(float v01);

private:
    Oscillator osc_;
    Noise noise_;
    Mixer mix_;
    FilterBank filters_;
    Envelope env_;
    Amp amp_;
    Lfo lfo1_;
    Lfo lfo2_;
    DistortionFx dist_;
    BitcrusherFx crush_;
    CompressorFx comp_;
    EqFx eq_;
    ChorusFx chorus_;
    FlangerFx flanger_;
    PhaserFx phaser_;
    TremoloFx tremolo_;
    DelayFx delay_;
    ReverbFx reverb_;
    Arpeggiator arp_;
    Sequencer seq_;
    bool legato_ = false;
    float glideSec_ = 0.f;
    std::array<float, kMaxBlock> oscBuf_{};
    std::array<float, kMaxBlock> noiseBuf_{};
    std::array<float, kMaxBlock> envBuf_{};
    std::array<float, kMaxBlock> lfo1Buf_{};
    std::array<float, kMaxBlock> lfo2Buf_{};
    std::array<float, kMaxBlock> centsBuf_{};
    std::array<float, kMaxBlock> octBuf_{};
    std::array<float, kMaxBlock> volBuf_{};
    float peak_ = 0.f;
    int heldNote_ = -1;
    int heldCount_ = 0;
    uint8_t heldNotes_[16]{};
    uint8_t heldVels_[16]{};
    bool sustain_ = false;
    uint8_t sustained_[16]{};
    int sustainedCount_ = 0;
    float bendRange_ = 2.f;
    float pitchBend_ = 0.f;  // -1..1
    float modWheel_ = 1.f;
    bool modSeen_ = false;
};

}  // namespace synth
