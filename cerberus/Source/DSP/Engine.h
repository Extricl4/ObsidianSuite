#pragma once
// =============================================================================
//  CERBERUS · the sound. A bass multiband rig in the Parallax style:
//
//  in -> INPUT -> GATE -> split into three bands (Linkwitz-Riley 24 dB/oct)
//        LOW  (below LOW PASS):  bus compressor, LOW LEVEL      (stays clean and solid)
//        MID  (between):         tube-style drive (4x oversampled), MID LEVEL
//        HIGH (above HIGH PASS): hard clipper for grind and clank (4x), HIGH LEVEL
//     -> sum -> EQUALIZER (high pass, 250/500/1000/1500 Hz, low pass) -> CAB (IR) -> OUTPUT
//
//  A band's switch bypasses that band's processing (the band then plays clean,
//  at unity), so all three off = the bass as it came in. Levels are set so the
//  default -12 dB on every band is unity gain (the page draws -12 dB on its 0 line).
//  The bass is processed in mono (stereo inputs are averaged); every output
//  channel gets the same signal.
//  Everything here is real-time safe: no allocation, no locks while playing.
// =============================================================================
#include "Core.h"
#include "Gate.h"
#include "Analyzer.h"
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <memory>

namespace cerb
{
struct Settings
{
    float in = 0.f, gate = -80.f, out = 0.f;
    bool gateOn = true;
    float lCmp = 50.f, lX = 200.f, lLvl = -12.f; bool lowOn = true;
    float mDrv = 50.f, mLvl = -12.f;             bool midOn = true;
    float hDrv = 50.f, hX = 800.f, hLvl = -12.f; bool highOn = true;
    float eHP = 40.f, e250 = 0.f, e500 = 0.f, e1k = 0.f, e1k5 = 0.f, eLP = 8100.f; bool eqOn = true;
    bool cabOn = true;
};

/** Exponential glide, updated once per sub-block (for filter frequencies and gains). */
struct Glide
{
    void reset (double sr, float ms, float v, int block, bool logDomain)
    {
        isLog = logDomain; k = 1.f - std::exp (-(float) block / (ms * 0.001f * (float) sr));
        cur = tgt = isLog ? std::log (v) : v; dirty = true;
    }
    void set (float v)        { tgt = isLog ? std::log (std::max (v, 1.0e-3f)) : v; }
    void snap()               { if (cur != tgt) { cur = tgt; dirty = true; } }
    /** true when the value moved (coefficients need updating) */
    bool step()
    {
        if (std::abs (tgt - cur) < 1.0e-4f) { if (cur != tgt || dirty) { cur = tgt; dirty = false; return true; } return false; }
        cur += (tgt - cur) * k; dirty = false; return true;
    }
    float value() const       { return isLog ? std::exp (cur) : cur; }
    float cur = 0.f, tgt = 0.f, k = 0.1f; bool isLog = false, dirty = true;
};

/** Low-band compressor: RMS detector (20 ms), soft knee, fast-ish attack, musical release. */
class BassComp
{
public:
    void prepare (double s);
    void reset()               { ms = 0.f; grS = 0.f; }
    void process (float* x, int n, float amount01, bool on);
    float gainReductionDb() const { return lastGr; }
private:
    float det = 0, att = 0, rel = 0, ms = 0, grS = 0, lastGr = 0;
    dsp::Smoother fade;
};

class Engine
{
public:
    Engine();
    ~Engine();
    void prepare (double sampleRate, int maxBlockSize);
    void reset();
    /** Mono, in place. n may be any size (it is cut into chunks of the prepared block size). */
    void process (float* x, int n, const Settings& s);
    /** Samples of delay the whole chain adds (the oversampling filters). Constant once prepared. */
    int latency() const                    { return lat; }
    /** A new cab IR (mono, at sample rate irSr). Call from any thread except the audio thread. */
    void setImpulse (juce::AudioBuffer<float>&& ir, double irSr);
    bool hasImpulse() const                { return impulseLoaded.load(); }

    float takeInPeak()                     { return inPeak.exchange (0.f); }
    float takeOutPeak()                    { return outPeak.exchange (0.f); }
    float gainReductionDb() const          { return grDb.load(); }
    SpectrumTap tap;

private:
    void chunk (float* x, int n, Settings s);
    void setCrossovers();
    void setEq();

    double sr = 48000.0; int maxBlock = 512, lat = 0;
    static constexpr int kSub = 32;

    dsp::Smoother inG, outG, gL, gM, gH, wM, wH, eqW, cabW;
    Glide xA, xB, drvM, drvH, eHP, eLP, g250, g500, g1k, g1k5;
    dsp::NoiseGate gate;
    BassComp comp;
    dsp::Biquad aLP1, aLP2, aHP1, aHP2, bLP1, bLP2, bHP1, bHP2, cLP1, cLP2, cHP1, cHP2;
    dsp::Biquad hp1, hp2, pk250, pk500, pk1k, pk1k5, lp1, lp2;
    std::unique_ptr<juce::dsp::Oversampling<float>> osM, osH;
    dsp::DcBlocker dcM, dcH;
    dsp::Biquad postM, postH;
    dsp::DelayLine lowDelay;
    juce::dsp::Convolution conv;
    std::vector<float> lowB, midB, highB, dry;
    float tanhBias = 0.f;

    std::atomic<float> inPeak { 0.f }, outPeak { 0.f }, grDb { 0.f };
    std::atomic<bool> impulseLoaded { false };
};
} // namespace cerb
