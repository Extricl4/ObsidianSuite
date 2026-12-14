#pragma once
// =============================================================================
//  LushTank: a "figure-8" reverb tank in the style of the classic studio plate
//  algorithms (two cross-fed branches of modulated allpasses, delays and
//  damping), scaled for size and sample rate, with taps for a wide stereo
//  output. Smoother and denser than a plain FDN (no metallic modes).
//  Shared by the celestial reverbs (Modules/CelestialModules.cpp) and AETHER's SPACE (Atmos.h).
// =============================================================================
#include "DspCore.h"

namespace obs::dsp
{
constexpr float kLushRef = 29761.f;                     // the reference rate the tank lengths are given at

inline float lushLimit (float x)                        // transparent below ~0.8, never above 1.5
{
    const float a = std::abs (x);
    return a < 0.8f ? x : std::copysign (0.8f + 0.7f * fastTanh ((a - 0.8f) / 0.7f), x);
}

// ---------------------------------------------------------------------------
/** Allpass whose delay line can be tapped (for the tank's output taps). */
class TapAllpass
{
public:
    void prepare (int maxLen)                  { line.prepare (maxLen); }
    void clear()                               { line.clear(); }
    inline float process (float x, float d, float g)
    {
        const float del = line.readCubic (d);
        const float v = x + g * del;
        line.push (v);
        return del - g * v;
    }
    inline float tap (float d) const           { return line.readLinear (d); }
private:
    DelayLine line;
};

/** Delay that remembers its read length (taps are read from it too). */
class TankDelay
{
public:
    void prepare (int maxLen)                  { line.prepare (maxLen); }
    void clear()                               { line.clear(); }
    inline float process (float x, float d)    { line.push (x); return line.readLinear (d); }
    inline float tap (float d) const           { return line.readLinear (d); }
private:
    DelayLine line;
};

// ---------------------------------------------------------------------------
/** Lush stereo reverb tank (see the top of the file). tick() takes a mono input plus optional
    per-side injections (shimmer, formants...) and returns the wet stereo pair. */
class LushTank
{
public:
    static constexpr float kMaxSize = 2.4f;

    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        const float k = sr / kLushRef * kMaxSize;
        for (int i = 0; i < 4; ++i) inDiff[i].prepare ((int) (kInDiff[i] * k) + 16);
        for (int s = 0; s < 2; ++s)
        {
            apMod[s].prepare ((int) ((kApMod[s] + 64) * k) + 16);
            for (int j = 0; j < 2; ++j) apExtra[s][j].prepare ((int) ((kApExtra[s][j] + 64) * k) + 16);
            del1[s].prepare ((int) (kDel1[s] * k) + 16);
            ap2[s].prepare ((int) (kAp2[s] * k) + 16);
            del2[s].prepare ((int) (kDel2[s] * k) + 16);
            lfo[s].setSampleRate (sampleRate); lfo[s].setPhase (s * 0.31f);
            drift[s].setSampleRate (sampleRate); drift[s].setPhase (0.13f + s * 0.5f);
        }
        set (0.7f, 6.f, 7000.f, 12000.f, 0.5f, 0.f, 0.f, false);
        clear();
    }
    void clear()
    {
        for (auto& d : inDiff) d.clear();
        for (int s = 0; s < 2; ++s)
        {
            apMod[s].clear(); apExtra[s][0].clear(); apExtra[s][1].clear();
            del1[s].clear(); ap2[s].clear(); del2[s].clear(); damp[s].reset(); fbk[s] = 0;
            driftSm[s] = 0;
        }
        bw.reset();
    }

    /** size 0..1, decay seconds, damping / bandwidth Hz, mod 0..1, density 0..1 (extra allpasses),
        drift 0..1 (slow random pitch wander), infinite = no decay at all. */
    void set (float size, float decayS, float dampHz, float bandwidthHz, float mod, float density, float driftAmt, bool infinite)
    {
        scale = sr / kLushRef * (0.35f + clampf (size, 0.f, 1.f) * (kMaxSize - 0.35f));
        inScale = sr / kLushRef * (0.6f + clampf (size, 0.f, 1.f) * 0.9f);
        dens = clampf (density, 0.f, 1.f);
        for (int s = 0; s < 2; ++s)
        {
            lenAp[s] = kApMod[s] * scale; lenD1[s] = kDel1[s] * scale; lenAp2[s] = kAp2[s] * scale; lenD2[s] = kDel2[s] * scale;
            lenX[s][0] = kApExtra[s][0] * scale; lenX[s][1] = kApExtra[s][1] * scale;
        }
        // one branch (half the loop): the decay gain is applied twice per branch
        const float branch = (lenAp[0] + lenD1[0] + lenAp2[0] + lenD2[0] + (dens > 0.01f ? lenX[0][0] + lenX[0][1] : 0.f)) / sr;
        const float g = std::pow (10.f, -3.f * branch * 0.5f / juce::jmax (0.1f, decayS));
        decay = infinite ? 0.99995f : juce::jmin (g, 0.9993f);
        decayDiff2 = clampf (decay + 0.15f, 0.25f, 0.5f);
        damp[0].setLowpass (sr, infinite ? 18000.f : dampHz); damp[1].setLowpass (sr, infinite ? 18000.f : dampHz);
        bw.setLowpass (sr, bandwidthHz);
        excursion = (2.f + 22.f * clampf (mod, 0.f, 1.f)) * sr / kLushRef;
        driftDepth = clampf (driftAmt, 0.f, 1.f) * 60.f * sr / kLushRef;
        const float rate = 0.35f + 0.9f * clampf (mod, 0.f, 1.f);
        lfo[0].setRate (rate); lfo[1].setRate (rate * 1.13f);
        drift[0].setRate (0.11f); drift[1].setRate (0.137f);
    }

    inline void tick (float in, float& outL, float& outR, float injL = 0.f, float injR = 0.f)
    {
        float x = bw.lp (in);
        static constexpr float g1[4] = { 0.75f, 0.75f, 0.625f, 0.625f };
        for (int i = 0; i < 4; ++i) x = inDiff[i].process (x, kInDiff[i] * inScale, g1[i]);

        float end[2];
        for (int s = 0; s < 2; ++s)
        {
            driftSm[s] += 0.0004f * (drift[s].next (Lfo::SampleHold) - driftSm[s]);       // smoothed random walk
            const float mod = lfo[s].next() * excursion + driftSm[s] * driftDepth;
            float a = lushLimit (x + fbk[1 - s] + (s == 0 ? injL : injR));
            a = apMod[s].process (a, juce::jmax (2.f, lenAp[s] + mod), 0.7f);
            if (dens > 0.01f)
            {
                a = apExtra[s][0].process (a, lenX[s][0] - 0.5f * mod, 0.55f * dens);
                a = apExtra[s][1].process (a, lenX[s][1] + 0.3f * mod, 0.5f * dens);
            }
            float b = del1[s].process (a, lenD1[s]);
            b = damp[s].lp (b) * decay;
            b = ap2[s].process (b, lenAp2[s], decayDiff2);
            end[s] = del2[s].process (b, lenD2[s]) * decay;
        }
        fbk[0] = end[0]; fbk[1] = end[1];

        // output taps (classic plate tap set, scaled with the tank)
        const float k = scale;
        outL = 0.6f * ( del1[1].tap (266 * k) + del1[1].tap (2974 * k) - ap2[1].tap (1913 * k) + del2[1].tap (1996 * k)
                      - del1[0].tap (1990 * k) - ap2[0].tap (187 * k) - del2[0].tap (1066 * k));
        outR = 0.6f * ( del1[0].tap (353 * k) + del1[0].tap (3627 * k) - ap2[0].tap (1228 * k) + del2[0].tap (2673 * k)
                      - del1[1].tap (2111 * k) - ap2[1].tap (335 * k) - del2[1].tap (121 * k));
    }

private:
    static constexpr float kInDiff[4] = { 142.f, 107.f, 379.f, 277.f };
    static constexpr float kApMod[2]  = { 672.f, 908.f };
    static constexpr float kApExtra[2][2] = { { 1213.f, 1597.f }, { 1361.f, 1789.f } };
    static constexpr float kDel1[2]   = { 4453.f, 4217.f };
    static constexpr float kAp2[2]    = { 1800.f, 2656.f };
    static constexpr float kDel2[2]   = { 3720.f, 3163.f };

    float sr = 48000, scale = 1, inScale = 1, decay = 0.5f, decayDiff2 = 0.5f, excursion = 16, driftDepth = 0, dens = 0;
    float lenAp[2] {}, lenD1[2] {}, lenAp2[2] {}, lenD2[2] {}, lenX[2][2] {}, fbk[2] {}, driftSm[2] {};
    Allpass inDiff[4];
    TapAllpass apMod[2], apExtra[2][2], ap2[2];
    TankDelay del1[2], del2[2];
    OnePole damp[2], bw;
    Lfo lfo[2], drift[2];
};
} // namespace obs::dsp
