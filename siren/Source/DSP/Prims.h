#pragma once
/*  Obsidian Synth · small DSP parts.
    - Svf: a zero-delay-feedback state-variable filter (Simper). Its lowpass, highpass, bandpass and notch have exactly the
      frequency response of the Web Audio (RBJ) biquads the browser preview was tuned on (same bilinear transform, same
      prewarp), so the presets sound the same, but it stays clean and stable while the cutoff moves every sample.
    - Halfband2x: 2x up / down sampling with a polyphase IIR halfband (two allpass chains, as in Laurent de Soras' HIIR),
      ~100 dB of image / alias rejection, for the drive's waveshaper.
    - WABiquad: the Web Audio biquad (kept for the few fixed filters), Rng, equal-power pan, fast tanh, exp2.        */
#include <cmath>
#include <vector>
#include <algorithm>
#include <cstdint>

namespace obs
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kTau = 2.0 * kPi;

inline float clampf (float v, float a, float b) noexcept { return v < a ? a : (v > b ? b : v); }
inline double clampd (double v, double a, double b) noexcept { return v < a ? a : (v > b ? b : v); }
inline double dbToGain (double db) noexcept { return std::pow (10.0, db / 20.0); }
/** one-pole coefficient for a time constant (setTargetAtTime): 63% of the way in tcSec */
inline double tcCoef (double tcSec, double sr) noexcept { return tcSec <= 0 ? 1.0 : 1.0 - std::exp (-1.0 / (tcSec * sr)); }
inline bool finite (double x) noexcept { return std::isfinite (x); }

/** tanh to ~1e-6 for |x| < 4.5, exactly +-1 beyond (a 7/6 Pade approximant): the drive's curve, 4x cheaper than std::tanh */
inline double fastTanh (double x) noexcept
{
    if (x > 4.97) return 1.0;
    if (x < -4.97) return -1.0;
    const double x2 = x * x;
    const double y = x * (135135.0 + x2 * (17325.0 + x2 * (378.0 + x2))) / (135135.0 + x2 * (62370.0 + x2 * (3150.0 + 28.0 * x2)));
    return y > 1.0 ? 1.0 : (y < -1.0 ? -1.0 : y);
}

/* ------------------------------------------------------------ state-variable filter */
struct Svf
{
    double ic1 = 0, ic2 = 0;           // per channel state
    inline void reset() noexcept { ic1 = ic2 = 0; }
    struct Coefs { double a1 = 1, a2 = 0, a3 = 0, k = 1.414; };
    /** cutoff in Hz, k = 1 / Q (plain Q) */
    static inline double gOf (double hz, double sr) noexcept { return std::tan (kPi * clampd (hz, 5.0, sr * 0.49) / sr); }
    static inline Coefs fromG (double g, double k) noexcept
    {
        Coefs c; c.k = k; c.a1 = 1.0 / (1.0 + g * (g + k)); c.a2 = g * c.a1; c.a3 = g * c.a2; return c;
    }
    static inline Coefs make (double hz, double k, double sr) noexcept { return fromG (gOf (hz, sr), k); }
    /** one sample: low, band (peak gain Q) and the input, for the caller to combine */
    inline void tick (const Coefs& c, double x, double& lp, double& bp) noexcept
    {
        const double v3 = x - ic2, v1 = c.a1 * ic1 + c.a2 * v3, v2 = ic2 + c.a2 * ic1 + c.a3 * v3;
        ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2;
        lp = v2; bp = v1;
    }
    inline double lowpass (const Coefs& c, double x) noexcept { double l, b; tick (c, x, l, b); return l; }
    inline double highpass (const Coefs& c, double x) noexcept { double l, b; tick (c, x, l, b); return x - c.k * b - l; }
    inline double bandpass (const Coefs& c, double x) noexcept { double l, b; tick (c, x, l, b); return c.k * b; }   // 0 dB peak, like RBJ / Web Audio
    inline double notch (const Coefs& c, double x) noexcept { double l, b; tick (c, x, l, b); return x - c.k * b; }
    /** the state went bad (it can't with sane input, but a host could send NaN): start again */
    inline void sanitize() noexcept { if (! finite (ic1) || ! finite (ic2) || std::abs (ic1) > 1e6 || std::abs (ic2) > 1e6) reset(); }
};
/** Web Audio's lowpass / highpass Q is in dB; the SVF wants k = 1 / Q */
inline double kFromDbQ (double qDb) noexcept { return 1.0 / std::pow (10.0, qDb / 20.0); }
inline double kFromQ (double q) noexcept { return 1.0 / std::max (1e-3, q); }

/* ------------------------------------------------------------ polyphase IIR halfband, 2x */
struct Halfband2x
{
    static constexpr int NC = 10;              // 10 allpass coefficients: ~100 dB stopband, transition 0.04 (passband to 0.46 fs)
    static const double* coefs() noexcept;     // designed once (elliptic, from the transition band)
    struct Chain
    {
        double x[NC] {}, y[NC] {};
        void reset() noexcept { std::fill (x, x + NC, 0.0); std::fill (y, y + NC, 0.0); }
        inline void run (double& a, double& b, const double* c) noexcept
        {
            for (int i = 0; i < NC; i += 2)
            {
                double t = (a - y[i]) * c[i] + x[i]; x[i] = a; y[i] = t; a = t;
                t = (b - y[i + 1]) * c[i + 1] + x[i + 1]; x[i + 1] = b; y[i + 1] = t; b = t;
            }
        }
    };
    Chain up, dn;
    void reset() noexcept { up.reset(); dn.reset(); }
    /** runs fn at twice the rate on x: up, fn on both samples, down */
    template <typename Fn> inline double process (double x, Fn&& fn) noexcept
    {
        const double* c = coefs();
        double e = x, o = x; up.run (e, o, c);              // e, o: the two upsampled samples (in time order)
        double s1 = fn (e), s0 = fn (o);                   // the downsampler takes them as (odd first, even second)
        dn.run (s0, s1, c);
        return 0.5 * (s0 + s1);
    }
    void sanitize() noexcept
    {
        for (int i = 0; i < NC; ++i)
            if (! finite (up.x[i]) || ! finite (up.y[i]) || ! finite (dn.x[i]) || ! finite (dn.y[i])) { reset(); return; }
    }
};

/* ------------------------------------------------------------ Web Audio biquad (fixed filters) */
struct WABiquad
{
    enum Type { LP, HP, BP, NOTCH };
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0, sr = 48000;
    void reset() noexcept { x1 = x2 = y1 = y2 = 0; }
    /** q: Web Audio's Q (dB for LP / HP) */
    void set (Type t, double f, double q) noexcept
    {
        f = clampd (f, 1e-3, sr * 0.49995);
        const double w0 = kTau * f / sr, c = std::cos (w0), s = std::sin (w0);
        double B0, B1, B2, A0, A1, A2;
        if (t == LP || t == HP)
        {
            const double al = s / (2.0 * std::pow (10.0, q / 20.0));
            if (t == LP) { B0 = (1 - c) / 2; B1 = 1 - c; B2 = (1 - c) / 2; } else { B0 = (1 + c) / 2; B1 = -(1 + c); B2 = (1 + c) / 2; }
            A0 = 1 + al; A1 = -2 * c; A2 = 1 - al;
        }
        else
        {
            const double al = s / (2.0 * std::max (1e-4, q));
            if (t == BP) { B0 = al; B1 = 0; B2 = -al; } else { B0 = 1; B1 = -2 * c; B2 = 1; }
            A0 = 1 + al; A1 = -2 * c; A2 = 1 - al;
        }
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
    }
    inline double process (double x) noexcept
    {
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = std::abs (y) < 1e-30 ? 0.0 : y;
        return y;
    }
};

/* ------------------------------------------------------------ noise */
struct Rng
{
    uint32_t s = 0x9E3779B9u;
    void seed (uint32_t v) noexcept { s = v ? v : 0x9E3779B9u; }
    inline float white() noexcept { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) ((double) s / 2147483648.0 - 1.0); }
    inline float uni() noexcept { return (white() + 1.f) * 0.5f; }
};

/* ------------------------------------------------------------ equal-power pan (StereoPannerNode, mono in) */
inline void panGains (double pan, double& l, double& r) noexcept
{
    const double x = (clampd (pan, -1, 1) + 1.0) * 0.25 * kPi;
    l = std::cos (x); r = std::sin (x);
}
} // namespace obs
