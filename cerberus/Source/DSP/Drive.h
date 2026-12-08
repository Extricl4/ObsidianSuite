#pragma once
// =============================================================================
//  CERBERUS · the two drives (they run inside 8x oversampling).
//
//  Both use the same nonlinearity, an asymmetric tanh  y = tanh(x + b) - tanh(b),
//  computed with first-order antiderivative anti-aliasing (ADAA): instead of the
//  curve's value at each sample, the average of the curve between this sample and
//  the last. Together with 8x oversampling that keeps the fold-back (the harsh,
//  inharmonic "digital fizz") of even a fully cranked drive far below the music.
//
//  MID (TubeDrive): two preamp stages, 60 % / 40 % of the gain.
//    Stage 1's bias rises with how hard the string is hit (sag), so digging in
//    gives more even harmonics and a warmer, rounder break-up; a coupling cap
//    (20 Hz) and a Miller roll-off (7 kHz) sit between the stages, a gentle
//    low-pass (6 kHz) after.
//  HIGH (GrindDrive): a diode-style asymmetric first stage, an op-amp roll-off
//    (9 kHz), a hard second stage, then a low-pass (6.5 kHz) and an anti-fizz
//    dip (-4 dB at 4.2 kHz): grind and clank without the buzz.
//
//  The engine measures each circuit once (Engine::calibrate) and puts back the level
//  it takes away or adds, so DRIVE adds grit (and a touch of volume at the top),
//  while the band's LEVEL sets how loud it is. A fixed correction: picking dynamics
//  and the drive's sustain stay as they are.
// =============================================================================
#include "Core.h"
#include <cmath>

namespace cerb::dsp
{
/** log(cosh(x)) without overflow. */
inline double logCosh (double x)
{
    const double a = std::abs (x);
    return a + std::log1p (std::exp (-2.0 * a)) - 0.69314718055994531;
}

/** y = tanh(x + b) - tanh(b), anti-aliased (ADAA, first order). */
struct AdaaTanh
{
    void reset() { xPrev = 0; fPrev = 0; bPrev = 1.0e9; primed = false; }
    float process (double x, double b)
    {
        if (b != bPrev) { tb = std::tanh (b); fPrev = F (xPrev, b); bPrev = b; }   // (bias changed: redo the old value)
        const double fx = F (x, b), d = x - xPrev;
        double y;
        if (! primed)                      { y = std::tanh (x + b) - tb; primed = true; }
        else if (std::abs (d) > 1.0e-6)    y = (fx - fPrev) / d;
        else                               y = std::tanh (0.5 * (x + xPrev) + b) - tb;
        xPrev = x; fPrev = fx;
        return (float) y;
    }
private:
    double F (double v, double b) const { return logCosh (v + b) - v * tb; }   // the curve's antiderivative
    double xPrev = 0, fPrev = 0, bPrev = 1.0e9, tb = 0; bool primed = false;
};

/** First-order TPT filter (low-pass; high-pass = input minus low-pass). */
struct TptOnePole
{
    void set (double sr, float fc) { const double g = std::tan (3.14159265358979 * std::min ((double) fc, sr * 0.45) / sr); G = (float) (g / (1.0 + g)); }
    void reset() { s = 0; }
    float lp (float x) { const float v = (x - s) * G; const float y = v + s; s = y + v; return y; }
    float hp (float x) { return x - lp (x); }
private:
    float G = 0.5f, s = 0;
};

class TubeDrive
{
public:
    void prepare (double osr)
    {
        envA = std::exp (-1.f / (0.003f * (float) osr)); envR = std::exp (-1.f / (0.120f * (float) osr));
        couple.set (osr, 20.f); miller.set (osr, 7000.f);
        post.set (Biquad::LP, osr, 6000.f, 0.6f);
        reset();
    }
    void reset() { st1.reset(); st2.reset(); couple.reset(); miller.reset(); post.reset(); env = 0; bias = 0.16; tick = 0; }
    /** g1, g2: the two stages' gains (linear) */
    float process (float x, float g1, float g2)
    {
        const float u = x * g1;
        const float a = std::abs (u);
        env = a > env ? envA * (env - a) + a : envR * (env - a) + a;
        if (++tick >= 8) { tick = 0; bias = 0.16 + 0.24 * std::min (1.0, (double) env * 0.6); }   // sag: harder = more asymmetric
        float y = st1.process (u, bias);
        y = miller.lp (couple.hp (y));
        y = st2.process ((double) y * g2, 0.04);
        return post.process (y);
    }
private:
    AdaaTanh st1, st2; TptOnePole couple, miller; Biquad post;
    float env = 0, envA = 0, envR = 0; double bias = 0.16; int tick = 0;
};

class GrindDrive
{
public:
    void prepare (double osr)
    {
        tight.set (osr, 120.f); opamp.set (osr, 9000.f); dc.set (osr, 15.f);
        post.set (Biquad::LP, osr, 6500.f, 0.7f);
        fizz.set (Biquad::Peak, osr, 4200.f, 1.1f, -4.f);
        reset();
    }
    void reset() { st1.reset(); st2.reset(); tight.reset(); opamp.reset(); dc.reset(); post.reset(); fizz.reset(); }
    float process (float x, float g1, float g2)
    {
        float y = st1.process ((double) tight.hp (x) * g1, 0.30);        // diode pair, slightly unmatched
        y = opamp.lp (y);
        y = st2.process ((double) y * g2, 0.0);                           // hard clipping stage
        y = dc.hp (y);
        return fizz.process (post.process (y));
    }
private:
    AdaaTanh st1, st2; TptOnePole tight, opamp, dc; Biquad post, fizz;
};

} // namespace cerb::dsp
