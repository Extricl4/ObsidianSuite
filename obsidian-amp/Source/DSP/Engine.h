#pragma once
// =============================================================================
//  OBSIDIAN · the sound. Mono in, mono out:
//
//    in -> GAIN (drive) -> [boost, for HIGH on II / III / V] -> the capture
//       -> 4x12 cab (amp-only captures, CAB on) -> BASS MID TREBLE DEPTH DETAIL
//       -> [LOW + LOWER voicing] -> LEVEL, MASTER -> out        (POWER off = dry)
//
//  The 9 captures are compiled into the plugin (Captures/*.nam) and all load at
//  prepare(). The switches pick one of 20 settings (see route()); a change of
//  capture crossfades (40 ms), so flipping a switch while playing never clicks.
//  Every setting is level matched (kMatchDb), so switching doesn't jump in volume.
// =============================================================================
#include "DspCore.h"
#include "NamEngine.h"
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace obsamp
{
struct Settings
{
    float gain = 5, bass = 5, mid = 5, treble = 5, level = 5, master = 5, depth = 5, detail = 5;   // 0..10
    int capture = 0;          // 0..4 = I..V
    int highlow = 0;          // 0 = HIGH, 1 = LOW
    int voice = 0;            // 0 = UPPER, 1 = LOWER
    bool power = true, cab = true;
};

constexpr int kCaptures = 9, kSettings = 20, kBoosts = 4;

struct CaptureInfo { const char* file; const char* who; bool rig; };
const CaptureInfo& captureInfo (int index);

/** What one switch setting plays. */
struct Route
{
    int cap = 0;              // which capture (0..8)
    int boost = -1;           // -1 none, 0/1 boost (UPPER/LOWER) in front of an amp-only capture, 2/3 in front of a full rig
    bool lowVoice = false;    // LOW + LOWER: the low-mid voicing after the amp
    int setting = 0;          // 0..19 = capture*4 + highlow*2 + voice
};
Route route (int capture, int highlow, int voice);

class Engine
{
public:
    Engine();
    ~Engine();

    /** Loads the captures (first time) and gets everything ready. Not on the audio thread.
        Returns an error message (empty when all 9 captures and the cab loaded). */
    juce::String prepare (double sampleRate, int maxBlock);
    /** Back to a clean start (also clears the captures' memory). Not on the audio thread. */
    void reset();
    /** Mono, in place. n may be any size. */
    void process (float* io, int n, const Settings& s);

    int latency() const                   { return lat; }
    bool cabReady() const                 { return cabConv.getCurrentIRSize() > 0; }
    int loadedCaptures() const;
    juce::String captureError() const     { return loadError; }
    float takeOutPeak()                   { return outPeak.exchange (0.f); }

    /** For the level-matching measurement only (the test app): plays every setting un-matched. */
    bool useLevelMatch = true;
    static const float kMatchDb[kSettings];
    static const float kRawTrimDb;          // CAB off: the raw amp, trimmed to play as loud as through the cab

private:
    void processChunk (float* x, int n, const Settings& s);
    void resetState();
    void updateTone (const Settings& s, const Route& r, bool snap);

    struct Voice
    {
        int cap = -1;
        float w = 0, wT = 0;                       // crossfade weight
        float g = 1, gT = 1;                       // level match (linear)
        std::array<float, kBoosts> b {}, bT {};    // how much of each boost feeds this capture
    };
    static constexpr int kVoices = 3;
    std::array<Voice, kVoices> voices;
    int nv = 0;

    std::vector<std::unique_ptr<obs::dsp::NamEngine>> caps;
    juce::String loadError;

    struct Boost
    {
        obs::dsp::Biquad hp, peak; float gain = 1.f; bool running = false;
        void set (double sr, int which);
        void process (const float* in, float* out, int n);
    };
    std::array<Boost, kBoosts> boosts;

    juce::dsp::Convolution cabConv { juce::dsp::Convolution::NonUniform { 512 } };
    bool cabMissing = false;
    std::vector<float> cabIr; double cabIrRate = 48000.0;    // the cab IR as recorded (unit energy)

    // tone: smoothed dB values, coefficients refreshed every 32 samples while they move
    enum { T_bass, T_mid, T_treble, T_detail, T_depth, T_voice, T_count };
    std::array<float, T_count> tCur {}, tTgt {};
    obs::dsp::Biquad fBass, fMid, fTreble, fDetail, fDepth, fVoiceMid, fVoiceHi;
    bool toneDirty = true;

    obs::dsp::Smoother driveSm, outSm, cabSm, powerSm, gateSm;
    obs::dsp::DcBlocker dc;

    std::vector<float> dryLine; int dryPos = 0, lat = 0;
    std::vector<float> xd, vin, vout, preCab, noCab, wet, dry;
    std::array<std::vector<float>, kBoosts> bbuf;
    int warm = 0;                 // samples left to run the amp before POWER fades it in
    bool ampIdle = true;
    double sr = 48000.0; int maxBlock = 512, rampLen = 1920;
    std::atomic<float> outPeak { 0.f };

    JUCE_DECLARE_NON_COPYABLE (Engine)
};
} // namespace obsamp
