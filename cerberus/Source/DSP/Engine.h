#pragma once
// =============================================================================
//  CERBERUS · the sound. A bass multiband rig in the Parallax style:
//
//  in -> TRANSPOSE (pitch, DSP/Transpose.h) -> INPUT -> split into three bands (Linkwitz-Riley 24 dB/oct)
//        LOW  (below LOW PASS):  opto compressor with look-ahead, LOW LEVEL   (stays clean and solid)
//        MID  (between):         a drive (TYPE: tube preamp, overdrive, grind or fuzz), MID LEVEL
//        HIGH (above HIGH PASS): a drive (same four types), HIGH LEVEL
//  (DSP/Drive.h; the drives run oversampled to ~384 kHz and anti-aliased). A drive adds
//  grit, not loudness: each circuit is measured in prepare() and its level put back.
//     -> sum -> GATE (its detector listens to the input, so it opens ~1.4 ms early)
//     -> EQUALIZER (high pass, 250/500/1000/1500 Hz, low pass) -> CAB (IR) -> OUTPUT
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
#include "Drive.h"
#include "Transpose.h"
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
    int mTyp = 0, hTyp = 2;                      // drive types (DriveBank::Type)
    float trans = 0.f;                           // semitones, -12..12 (0 = off)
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

/** How much a drive circuit changes a band's level at each drive setting (measured in prepare()),
    so the engine can bring it back: DRIVE adds grit, not volume. */
struct DriveCal
{
    static constexpr int kPoints = 25;
    static constexpr float kStepDb = 2.f;
    std::array<float, kPoints> db {};       // make-up (dB) at 0, 2, 4 ... 48 dB of drive gain
    float makeupDb (float gDb) const;
};

/** Low-band compressor, opto-style: a peak + RMS detector, a 1 ms attack with look-ahead (the low band
    is delayed anyway to line up with the oversampled bands, so the compressor sees each note ~1.4 ms
    before it plays and catches the pick attack), and a release that gets slower the longer it has been
    compressing (quick on single hits, smooth and pump-free on sustained playing). The engine then
    adds a fixed make-up gain, so a typical bass keeps its loudness and COMPRESSION changes the dynamics. */
class BassComp
{
public:
    void prepare (double s);
    void reset()               { ms = 0.f; pk = 0.f; grS = 0.f; sustain = 0.f; }
    void snapTo (float amount01, bool on) { aS = dsp::clampf (amount01, 0.f, 1.f); fade.snap (on ? 1.f : 0.f); }
    /** Reads x (not delayed) and writes the gain to apply to the delayed band. */
    void computeGain (const float* x, float* gain, int n, float amount01, bool on);
    float gainReductionDb() const { return lastGr; }
private:
    static float curve (float levelDb, float thr, float ratio, float knee);
    float rmsK = 0, pkA = 0, pkR = 0, att = 0, relFast = 0, relSlow = 0, susK = 0, aK = 0;
    float ms = 0, pk = 0, grS = 0, sustain = 0, lastGr = 0, aS = 0.5f;   // aS: the COMPRESSION knob, smoothed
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
    /** Samples of delay the whole chain adds now: the oversampling filters, plus TRANSPOSE's while it's on
        (it changes when TRANSPOSE is switched on/off or moved between up and down). */
    int latency() const                    { return lat + transLat.load (std::memory_order_relaxed); }
    /** What latency() will be with these settings (for prepareToPlay, before any audio). */
    int latencyFor (const Settings& s) const;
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

    double sr = 48000.0; int maxBlock = 512, lat = 0, osFactor = 8, osOrder = 3;
    static constexpr int kSub = 32;
    bool primed = false;                      // false until the first block after prepare()/reset(): then every
    void prime (const Settings&);             // knob jumps straight to its value (a bounce starts settled)
    float law (float knob) const;

    dsp::Smoother inG, outG, gL, gM, gH, wM, wH, eqW, cabW;
    Glide xA, xB, drvM, drvH, eHP, eLP, g250, g500, g1k, g1k5;
    dsp::NoiseGate gate;
    BassComp comp;
    dsp::BiquadD aLP1, aLP2, aHP1, aHP2, bLP1, bLP2, bHP1, bHP2, cLP1, cLP2, cHP1, cHP2;
    dsp::BiquadD hp1, hp2, pk250, pk500, pk1k, pk1k5, lp1, lp2;
    dsp::DcBlocker dcM, dcH;
    std::unique_ptr<juce::dsp::Oversampling<float>> osM, osH;
    dsp::DriveBank bankM, bankH;
    std::array<DriveCal, dsp::DriveBank::kNumTypes> calM, calH;
    // TRANSPOSE: on/off and between directions it fades out, switches, fades back in (8 ms each way)
    dsp::BassTranspose shifter;
    int transCur = 0, transWant = 0; bool shifterOn = false;
    float transGain = 1.f, transStep = 0.f; int transPhase = 0;     // 0 steady, 1 fading out, 2 fading in
    std::atomic<int> transLat { 0 };
    void applyTranspose (int semis);
    static int semisOf (float t)           { return (int) std::lround (dsp::clampf (t, -12.f, 12.f)); }
    static constexpr float kMidMaxDb = 40.f, kHighMaxDb = 46.f;
    void calibrate();
    dsp::DelayLine lowDelay;
    juce::dsp::Convolution conv;
    std::vector<float> lowB, midB, highB, dry, lowGain, gateGain, transB;

    std::atomic<float> inPeak { 0.f }, outPeak { 0.f }, grDb { 0.f };
    std::atomic<bool> impulseLoaded { false };
};
} // namespace cerb
