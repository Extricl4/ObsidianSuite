#pragma once
// =============================================================================
//  CHARACTER: the last stage of Obsidian Ambience, after the engine.
//    CLEAN   nothing
//    ANALOG  a warm, slightly asymmetric drive, a tape-like pitch drift (a few
//            cents, never the same on both sides) and a gentle top end
//    8-BIT   a lower sample rate and 8-bit steps (chiptune grit), softened a
//            little so it doesn't tear your ears
//    VHS     a worn tape: wow and flutter, tape saturation, a dark and thin
//            band (70 Hz .. 6 kHz), hiss, and now and then a dropout
//  Switching crossfades (a few ms out and in), so it never clicks.
//  Every mode sits about as loud as CLEAN (measured on the scenes).
// =============================================================================
#include "DSP/DspCore.h"

namespace obs::amb
{
using namespace obs::dsp;

class Character
{
public:
    enum Mode { Clean, Analog, Bits, Vhs, kModes };

    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        for (auto& l : line) l.prepare ((int) (0.02f * sr) + 16);
        warmL.setLowpass (sr, 15000.f); warmR.a = warmL.a;
        bitLpL.setLowpass (sr, 9000.f); bitLpR.a = bitLpL.a;
        for (int c = 0; c < 2; ++c)
        {
            vhsHp[c].set (Biquad::HP, sr, 70.f, 0.6f);
            vhsLp[c].set (Biquad::LP, sr, 6000.f, 0.65f);
            vhsMid[c].set (Biquad::Peak, sr, 1400.f, 0.8f, 1.5f);
        }
        hissLp.setLowpass (sr, 7000.f); hissHp.setLowpass (sr, 900.f);
        fadeStep = 1.f / (0.006f * sr);
        reset();
    }
    void reset()
    {
        for (auto& l : line) l.clear();
        warmL.reset(); warmR.reset(); bitLpL.reset(); bitLpR.reset(); hissLp.reset(); hissHp.reset();
        for (int c = 0; c < 2; ++c) { vhsHp[c].reset(); vhsLp[c].reset(); vhsMid[c].reset(); driftSm[c] = 0; driftTo[c] = 0; }
        holdL = holdR = 0; holdPh = 1; wowPh = 0; flPh = 0.3f; dropEnv = 1; dropT = 0; dropLeft = 0;
        fade = 1; cur = target;
    }

    void process (float* L, float* R, int n, int mode)
    {
        target = juce::jlimit (0, kModes - 1, mode);
        for (int i = 0; i < n; ++i)
        {
            // crossfade: out, switch, in
            if (cur != target) { fade -= fadeStep; if (fade <= 0.f) { fade = 0.f; cur = target; clearState(); } }
            else if (fade < 1.f) fade = juce::jmin (1.f, fade + fadeStep);
            float l = L[i], r = R[i];
            switch (cur)
            {
                case Analog: analog (l, r); break;
                case Bits:   bits (l, r); break;
                case Vhs:    vhs (l, r); break;
                default: break;
            }
            L[i] = l * fade; R[i] = r * fade;
        }
    }

private:
    void clearState()
    {
        for (auto& l : line) l.clear();
        warmL.reset(); warmR.reset(); bitLpL.reset(); bitLpR.reset();
        for (int c = 0; c < 2; ++c) { vhsHp[c].reset(); vhsLp[c].reset(); vhsMid[c].reset(); }
        holdPh = 1;
    }
    inline float rnd()  { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (s >> 8) * (1.0f / 8388608.0f) - 1.f; }   // -1..1

    // ---- ANALOG: drive with a little even harmonic, a slow pitch drift, a soft top
    inline void analog (float& l, float& r)
    {
        static constexpr float kDrive = 2.2f, kBias = 0.12f;
        const float b0 = fastTanh (kBias);
        auto drive = [b0] (float x) { return (fastTanh (x * kDrive + kBias) - b0) / kDrive; };
        // drift: each side wanders on its own, about +-3 cents, a new target every second or so
        for (int c = 0; c < 2; ++c)
        {
            if ((tick & 1023) == (c ? 511 : 0)) driftTo[c] = rnd();
            driftSm[c] += (driftTo[c] - driftSm[c]) * 0.00004f;
        }
        ++tick;
        line[0].push (l); line[1].push (r);
        const float base = 0.004f * sr, dep = 0.0012f * sr;
        l = line[0].readCubic (base + dep * driftSm[0]); r = line[1].readCubic (base + dep * driftSm[1]);
        l = warmL.lp (drive (l * kIn)) * kOutAnalog; r = warmR.lp (drive (r * kIn)) * kOutAnalog;
        l += rnd() * 1.5e-5f; r += rnd() * 1.5e-5f;                     // the faintest noise floor
    }

    // ---- 8-BIT: sample and hold at about 11 kHz, 8-bit steps, then softened
    inline void bits (float& l, float& r)
    {
        holdPh += 11025.f / sr;
        if (holdPh >= 1.f)
        {
            holdPh -= 1.f;
            constexpr float q = 127.f;
            holdL = std::round (clampf (l * kBitIn, -1.f, 1.f) * q) / q;
            holdR = std::round (clampf (r * kBitIn, -1.f, 1.f) * q) / q;
        }
        l = bitLpL.lp (holdL) * kBitOut; r = bitLpR.lp (holdR) * kBitOut;
    }

    // ---- VHS: wow and flutter, tape saturation, a narrow band, hiss and dropouts
    inline void vhs (float& l, float& r)
    {
        wowPh += 0.42f / sr; if (wowPh >= 1.f) wowPh -= 1.f;
        flPh += 7.3f / sr; if (flPh >= 1.f) flPh -= 1.f;
        if ((tick & 255) == 0) driftTo[0] = rnd();
        driftSm[0] += (driftTo[0] - driftSm[0]) * 0.0006f;
        ++tick;
        // delay modulation: wow about 12 cents, flutter about 3, a little random
        const float mod = 0.0024f * std::sin (kTwoPi * wowPh) + 0.00004f * std::sin (kTwoPi * flPh) + 0.0004f * driftSm[0];
        const float d = (0.007f + mod) * sr;
        const float m = 0.5f * (l + r), sd = 0.5f * (l - r) * 0.7f;   // a little narrower
        line[0].push (m + sd); line[1].push (m - sd);
        l = line[0].readCubic (d); r = line[1].readCubic (d + 0.00015f * sr);
        // dropouts: now and then the level dips for a moment
        if (dropLeft > 0) { --dropLeft; dropT = 0.35f + 0.3f * (float) (s & 255) / 255.f; }
        else { dropT = 1.f; if (rnd() > 1.f - 2.f * 0.06f / sr) dropLeft = (int) ((0.06f + 0.14f * (0.5f + 0.5f * rnd())) * sr); }
        dropEnv += (dropT - dropEnv) * 0.002f;
        // hiss (taped too: it wobbles in level with the wow)
        const float h = hissLp.lp (rnd()); const float hiss = (h - hissHp.lp (h)) * 3.0e-4f * (1.f + 0.2f * std::sin (kTwoPi * wowPh));
        for (int c = 0; c < 2; ++c)
        {
            float& x = c == 0 ? l : r;
            x = fastTanh (x * kIn * 1.6f) / 1.6f;
            x = vhsMid[c].process (vhsLp[c].process (vhsHp[c].process (x)));
            x = x * dropEnv * kOutVhs + hiss;
        }
    }

    // input / output trims (the engine's output sits around -30 dBFS, peaks near -12): drive needs a push in
    static constexpr float kIn = 4.f, kOutAnalog = 0.25f * 1.06f, kBitIn = 2.f, kBitOut = 0.5f * 1.0f, kOutVhs = 0.25f * 1.25f;

    float sr = 48000.f;
    DelayLine line[2];
    OnePole warmL, warmR, bitLpL, bitLpR, hissLp, hissHp;
    Biquad vhsHp[2], vhsLp[2], vhsMid[2];
    float driftSm[2] {}, driftTo[2] {};
    float holdL = 0, holdR = 0, holdPh = 1, wowPh = 0, flPh = 0.3f, dropEnv = 1, dropT = 1;
    int dropLeft = 0; uint32_t tick = 0, s = 0x9E3779B9u;
    float fade = 1, fadeStep = 0.004f; int cur = Clean, target = Clean;
};
} // namespace obs::amb
