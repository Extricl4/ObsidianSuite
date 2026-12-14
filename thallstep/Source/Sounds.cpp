#include "Sounds.h"
#include <algorithm>
#include <functional>
#include <random>

namespace thall
{
namespace
{
constexpr double TAU = 6.283185307179586, PI = 3.141592653589793;

struct R
{
    double SR;
    std::mt19937 rng;
    std::uniform_real_distribution<float> uni { -1.0f, 1.0f };
    float rnd() { return uni (rng); }
    double rnd01() { return (uni (rng) + 1.0f) * 0.5; }

    Buffer T (double s) const { return Buffer ((size_t) std::max (1.0, std::ceil (s * SR)), 0.0f); }
    Buffer noise (size_t n) { Buffer a (n); for (auto& v : a) v = rnd(); return a; }

    static Buffer& dist (Buffer& a, double k) { for (auto& v : a) v = (float) std::tanh (v * k); return a; }
    Buffer& lp1 (Buffer& a, double fc) const
    {
        const double k = 1.0 - std::exp (-TAU * fc / SR); double y = 0;
        for (auto& v : a) { y += k * (v - y); v = (float) y; }
        return a;
    }
    Buffer& hp1 (Buffer& a, double fc) const
    {
        const double k = std::exp (-TAU * fc / SR); double y = 0, p = 0;
        for (auto& v : a) { const double x = v; y = k * (y + x - p); p = x; v = (float) y; }
        return a;
    }
    enum Mode { LP, BP, HP };
    // the page's double-sampled Chamberlin SVF; fc may follow time
    template <typename F>
    Buffer& svfT (Buffer& a, F fc, double q, Mode mode) const
    {
        double lo = 0, bp = 0; const double d = 1.0 / q;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const double F_ = 2.0 * std::sin (PI * std::min (fc ((double) i / SR), 14000.0) / (2.0 * SR));
            const double x = a[i]; double o = 0;
            for (int k = 0; k < 2; ++k)
            {
                lo += F_ * bp; const double hi = x - lo - d * bp; bp += F_ * hi;
                o = mode == BP ? bp : mode == HP ? hi : lo;
            }
            a[i] = (float) o;
        }
        return a;
    }
    Buffer& svf (Buffer& a, double fc, double q, Mode m) const { return svfT (a, [fc] (double) { return fc; }, q, m); }

    static Buffer& norm (Buffer& a, double p = 0.95)
    {
        float m = 0; for (auto v : a) m = std::max (m, std::abs (v));
        if (m > 0) for (auto& v : a) v = (float) (v * p / m);
        return a;
    }
    Buffer& fades (Buffer& a, double inMs = 1, double outMs = 5) const
    {
        const size_t n1 = (size_t) std::floor (inMs / 1000 * SR), n2 = (size_t) std::floor (outMs / 1000 * SR), L = a.size();
        for (size_t i = 0; i < n1 && i < L; ++i) a[i] *= (float) ((double) i / (double) n1);
        for (size_t i = 0; i < n2 && i < L; ++i) a[L - 1 - i] *= (float) ((double) i / (double) n2);
        return a;
    }
    static double frac (double x) { return x - std::floor (x); }

    template <typename F>
    Buffer sawsT (double len, std::vector<double> det, F fn)
    {
        auto a = T (len); std::vector<double> ph (det.size()); for (auto& p : ph) p = rnd01();
        for (size_t i = 0; i < a.size(); ++i)
        {
            const double b = fn ((double) i / SR); double s = 0;
            for (size_t j = 0; j < det.size(); ++j) { ph[j] += b * det[j] / SR; ph[j] -= std::floor (ph[j]); s += ph[j] * 2 - 1; }
            a[i] = (float) (s / (double) det.size());
        }
        return a;
    }
    Buffer saws (double f, double len, std::vector<double> det) { return sawsT (len, std::move (det), [f] (double) { return f; }); }

    struct KickOpts { double len, punch, ptau, drive, tail, fade, click, lpf, decay = 0; };
    Buffer kickB (double r, const KickOpts& o)
    {
        auto a = T (o.len); double ph = 0; const double tf = r;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const double t = (double) i / SR, f = tf + (o.punch - tf) * std::exp (-t / o.ptau); ph += f / SR;
            const double env = (t < o.tail ? 1.0 : std::max (0.0, 1.0 - (t - o.tail) / o.fade)) * (o.decay > 0 ? std::exp (-t / o.decay) : 1.0);
            a[i] = (float) (std::sin (TAU * ph) * env * std::min (1.0, t / 0.0015));
        }
        dist (a, o.drive); lp1 (a, o.lpf); lp1 (a, o.lpf * 1.6);
        const size_t n = (size_t) std::floor (0.006 * SR);
        for (size_t i = 0; i < n && i < a.size(); ++i) a[i] += (float) (rnd() * o.click * (1.0 - (double) i / (double) n));
        return std::move (fades (norm (a), 0, 4));
    }
    Buffer rawKick (double r)
    {
        auto a = kickB (r, { .55, 380, .012, 4, .34, .16, .4, 6000 }); auto b = a;
        svfT (b, [] (double t) { return 350 + 1600 * std::exp (-t / .22); }, 5, BP);
        for (size_t i = 0; i < a.size(); ++i) a[i] = (float) std::tanh ((a[i] * .7 + b[i] * 1.6) * 5);
        lp1 (a, 3200); return std::move (fades (norm (a), 0, 4));
    }
    Buffer revBass (double r, double bpm)
    {
        const double len = 2 * 60 / bpm / 4;
        auto a = kickB (r, { len, r, .001, 9, len, .01, 0, 2400, len * .45 });
        std::reverse (a.begin(), a.end()); return std::move (fades (norm (a, .9), 2, 3));
    }
    Buffer tek (double r, double bpm)
    {
        const double len = std::min (60 / bpm / 4 * .95, .22);
        auto a = saws (r * 2, len, { .994, 1, 1.006 });
        svfT (a, [] (double t) { return 300 + 3500 * std::exp (-t / .035); }, 2.5, LP); dist (a, 5);
        for (size_t i = 0; i < a.size(); ++i) a[i] *= (float) std::exp (-(double) i / SR / .09);
        return std::move (fades (norm (a, .9), 1, 4));
    }
    Buffer wobble (double r, double bpm)
    {
        const double len = 8 * 60 / bpm / 4, rate = 2 * bpm / 60;
        auto a = saws (r * 2, len, { 1, 1.003 });
        svfT (a, [rate] (double t) { return 120 + 2600 * (.5 - .5 * std::cos (TAU * rate * t)); }, 4, LP); dist (a, 4);
        for (size_t i = 0; i < a.size(); ++i) a[i] += (float) (.45 * std::sin (TAU * r * (double) i / SR));
        return std::move (fades (norm (a, .9), 3, 10));
    }
    Buffer growl (double r, double bpm)
    {
        const double len = 4 * 60 / bpm / 4, rate = 4 * bpm / 60, f = r * 2;
        auto a = T (len); double c = 0, m = 0;
        auto L = [rate] (double t) { return .5 - .5 * std::cos (TAU * rate * t); };
        for (size_t i = 0; i < a.size(); ++i)
        {
            const double t = (double) i / SR; c += f / SR; m += f * 1.5 / SR;
            a[i] = (float) std::sin (TAU * c + (2 + 3 * L (t)) * std::sin (TAU * m));
        }
        dist (a, 3);
        auto b1 = a, b2 = a, b3 = a;
        svfT (b1, [&] (double t) { return 400 + 250 * L (t); }, 6, BP);
        svfT (b2, [&] (double t) { return 750 + 700 * L (t); }, 6, BP);
        svf (b3, 2400, 6, BP);
        for (size_t i = 0; i < a.size(); ++i) a[i] = b1[i] + .7f * b2[i] + .35f * b3[i];
        norm (a); dist (a, 5); lp1 (a, 6000);
        for (size_t i = 0; i < a.size(); ++i) a[i] += (float) (.4 * std::sin (TAU * r * (double) i / SR));
        return std::move (fades (norm (a, .9), 3, 10));
    }
    Buffer reese (double r, double bpm)
    {
        const double len = 8 * 60 / bpm / 4;
        auto a = saws (r * 2, len, { .993, 1, 1.007 });
        svfT (a, [] (double t) { return 500 + 350 * std::sin (TAU * .7 * t); }, 1.5, LP); dist (a, 2.5);
        for (size_t i = 0; i < a.size(); ++i) a[i] += (float) (.4 * std::sin (TAU * r * (double) i / SR));
        return std::move (fades (norm (a, .9), 10, 20));
    }
    Buffer chug (double r)
    {
        auto a = T (.32); double p1 = 0, p2 = 0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            p1 += r * 2 / SR; p2 += r * 2 * 1.004 / SR;
            a[i] = (float) ((frac (p1) < .5 ? 1 : -1) * .5 + (frac (p2) * 2 - 1) * .5);
        }
        svfT (a, [] (double t) { return 260 + 2200 * std::exp (-t / .045); }, 2, LP); dist (a, 14); lp1 (a, 4500);
        for (size_t i = 0; i < a.size(); ++i) a[i] *= (float) std::exp (-(double) i / SR / .14);
        return std::move (fades (norm (a, .9), 1, 6));
    }
    Buffer screech (double r)
    {
        const double len = .42, f0 = r * 16; auto a = T (len); double c = 0, m = 0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const double t = (double) i / SR, f = f0 * std::pow (2.0, 7 * std::exp (-t / .04) / 12); c += f / SR; m += f * 2 / SR;
            a[i] = (float) std::sin (TAU * c + (4 * std::exp (-t / .15) + 1.2) * std::sin (TAU * m));
        }
        dist (a, 6); svfT (a, [len] (double t) { return 2800 - 1400 * t / len; }, 2.2, BP); dist (a, 3);
        for (size_t i = 0; i < a.size(); ++i) { const double t = (double) i / SR; if (t > len - .08) a[i] *= (float) ((len - t) / .08); }
        return std::move (fades (norm (a, .85), 3, 4));
    }
    Buffer hoover (double r)
    {
        const double len = .5, b = r * 8;
        auto a = sawsT (len, { .985, .993, 1, 1.007, 1.015 }, [b] (double t) { return b * std::pow (2.0, -4 * std::exp (-t / .06) / 12); });
        svf (a, 3200, 1, LP); dist (a, 1.8);
        for (size_t i = 0; i < a.size(); ++i) { const double t = (double) i / SR; a[i] *= (float) (t < .25 ? 1 : std::exp (-(t - .25) / .12)); }
        return std::move (fades (norm (a, .85), 4, 6));
    }
    Buffer stab (double r)
    {
        const double len = .5; auto a = T (len);
        for (int s : { 0, 3, 7 })
        {
            auto x = saws (r * 8 * std::pow (2.0, s / 12.0), len, { .99, .995, 1, 1.005, 1.01 });
            for (size_t i = 0; i < a.size(); ++i) a[i] += x[i];
        }
        svfT (a, [] (double t) { return 1200 + 6000 * std::exp (-t / .08); }, 1, LP);
        for (size_t i = 0; i < a.size(); ++i) a[i] *= (float) std::exp (-(double) i / SR / .18);
        dist (norm (a), 1.3); return std::move (fades (norm (a, .85), 2, 6));
    }
    Buffer thallChord (double r)
    {
        const double len = .7; auto a = T (len);
        for (double k : { 1.0, std::pow (2.0, 1 / 12.0), std::pow (2.0, 6 / 12.0) })
        {
            double p = 0, q = 0;
            for (size_t i = 0; i < a.size(); ++i)
            {
                p += r * 4 * k / SR; q += r * 4 * k * 1.003 / SR;
                a[i] += (float) ((frac (p) < .5 ? .5 : -.5) + (frac (q) - .5));
            }
        }
        svfT (a, [] (double t) { return 400 + 2500 * std::exp (-t / .1); }, 1.5, LP); dist (norm (a), 9); lp1 (a, 5000);
        for (size_t i = 0; i < a.size(); ++i) a[i] *= (float) std::exp (-(double) i / SR / .3);
        return std::move (fades (norm (a, .85), 1, 8));
    }
    Buffer clapS()
    {
        auto a = T (.4);
        for (size_t i = 0; i < a.size(); ++i)
        {
            const double t = (double) i / SR; double e = 0;
            for (double o : { 0.0, .011, .022 }) if (t >= o) e = std::max (e, std::exp (-(t - o) / .005));
            if (t >= .03) e = std::max (e, .8 * std::exp (-(t - .03) / .08));
            a[i] = (float) (rnd() * e);
        }
        svf (a, 1300, 1.3, BP); dist (norm (a), 2); return std::move (fades (norm (a), 0, 5));
    }
    Buffer snare()
    {
        auto a = T (.35); auto n = noise (a.size()); hp1 (n, 1200); double ph = 0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const double t = (double) i / SR; ph += (180 + 60 * std::exp (-t / .02)) / SR;
            a[i] = (float) (n[i] * std::exp (-t / .08) + .8 * std::sin (TAU * ph) * std::exp (-t / .05));
        }
        dist (norm (a), 1.5); return std::move (fades (norm (a), 0, 5));
    }
    Buffer rim()
    {
        auto a = T (.12); auto n = noise (a.size()); svf (n, 2200, 3, BP);
        for (size_t i = 0; i < a.size(); ++i)
        {
            const double t = (double) i / SR;
            a[i] = (float) (n[i] * std::exp (-t / .012) * .3 + .6 * std::sin (TAU * 820 * t) * std::exp (-t / .02));
        }
        return std::move (fades (norm (a, .85), 0, 4));
    }
    Buffer metal (double len, double tau, double hp, double nz)
    {
        static const double M[] = { 400, 563, 673, 812, 1007, 1210 };
        auto a = T (len);
        for (size_t i = 0; i < a.size(); ++i)
        {
            const double t = (double) i / SR; double s = 0;
            for (double f : M) s += std::sin (TAU * f * 3.1 * t) > 0 ? 1 : -1;
            a[i] = (float) ((s / 6 * .6 + rnd() * nz) * std::exp (-t / tau));
        }
        hp1 (a, hp); hp1 (a, hp); return std::move (fades (norm (a, .8), 0, 5));
    }
    Buffer hatC()
    {
        auto a = T (.09);
        for (size_t i = 0; i < a.size(); ++i) a[i] = (float) (rnd() * std::exp (-(double) i / SR / .018));
        hp1 (a, 7000); hp1 (a, 7000); return std::move (fades (norm (a, .75), 0, 4));
    }
    Buffer impact()
    {
        auto a = T (2.4); double ph = 0; auto n = noise (a.size()); lp1 (n, 1800);
        for (size_t i = 0; i < a.size(); ++i)
        {
            const double t = (double) i / SR; ph += (28 + 47 * std::exp (-t / .6)) / SR;
            a[i] = (float) (std::sin (TAU * ph) * std::exp (-t / .8) + .6 * n[i] * std::exp (-t / .35));
        }
        dist (norm (a), 2); return std::move (fades (norm (a), 0, 20));
    }
    Buffer sweep (double len, bool up)
    {
        auto a = T (len); auto n = noise (a.size());
        svfT (n, [len, up] (double t) { const double p = t / len; return up ? 300 * std::pow (30.0, p) : 9000 * std::pow (1.0 / 40, p); }, 2, BP);
        double ph = 0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const double p = (double) i / (double) a.size(), f = up ? 110 * std::pow (8.0, p) : 880 * std::pow (1.0 / 8, p);
            ph += f / SR; const double g = up ? p * p : (1 - p) * (1 - p);
            a[i] = (float) ((n[i] * .7 + (frac (ph) * 2 - 1) * .3) * g);
        }
        return std::move (fades (norm (a, .85), 2, up ? 3 : 20));
    }
    Buffer vacuum (double bpm)
    {
        const double len = 8 * 60 / bpm / 4; auto a = T (len); auto n = noise (a.size());
        svfT (n, [len] (double t) { return 200 * std::pow (35.0, t / len); }, 1.4, BP);
        double ph = 0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const double p = (double) i / (double) a.size(); ph += 55 * std::pow (8.0, p) / SR;
            a[i] = (float) ((n[i] + (frac (ph) * 2 - 1) * .35) * p * p * p);
        }
        return std::move (fades (norm (a, .9), 2, 2));
    }
    Buffer subdrop()
    {
        auto a = T (1.9); double ph = 0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const double t = (double) i / SR; ph += (27 + 103 * std::exp (-t / .45)) / SR;
            a[i] = (float) (std::sin (TAU * ph) * std::exp (-t / 1.1));
        }
        dist (a, 2); return std::move (fades (norm (a), 1, 20));
    }
};

const SoundInfo kSounds[numSounds] = {
    { "Hardstyle kick", kick, true, false }, { "Hardtekk kick", kick, true, false }, { "Rawstyle kick", kick, true, false }, { "Dubstep kick", kick, true, false },
    { "Clap", clap, false, false }, { "Snare", clap, false, false }, { "Rimshot", clap, false, false },
    { "Closed hat", hat, false, false }, { "Open hat", hat, false, false }, { "Ride", hat, false, false },
    { "Tek bass", bass, true, true }, { "Reverse bass", bass, true, true }, { "Wobble bass", bass, true, true },
    { "Growl bass", bass, true, true }, { "Reese bass", bass, true, true }, { "Thall chug", bass, true, false },
    { "Screech", lead, true, false }, { "Hoover", lead, true, false }, { "Supersaw stab", lead, true, false }, { "Thall chord", lead, true, false },
    { "Impact", fx, false, false }, { "Crash", fx, false, false }, { "Riser", fx, false, true }, { "Downlifter", fx, false, true },
    { "Vacuum", fx, false, true }, { "Sub drop", fx, false, false },
};
}

const SoundInfo& sound (int i) { return kSounds[std::clamp (i, 0, numSounds - 1)]; }

const char* categoryName (Category c)
{
    static const char* n[] = { "Kick", "Clap / Snare", "Hats", "Bass", "Lead", "FX" };
    return n[std::clamp ((int) c, 0, 5)];
}

int firstSoundOf (Category c)
{
    for (int i = 0; i < numSounds; ++i) if (kSounds[i].cat == c) return i;
    return 0;
}

int countOf (Category c)
{
    int n = 0; for (auto& s : kSounds) if (s.cat == c) ++n;
    return n;
}

Buffer render (int index, double r, double bpm, double sr, uint32_t seed)
{
    R g { sr, std::mt19937 (seed) };
    bpm = std::clamp (bpm, 40.0, 300.0);
    switch (std::clamp (index, 0, numSounds - 1))
    {
        case 0:  return g.kickB (r, { .5, 350, .014, 9, .3, .15, .35, 2600 });
        case 1:  return g.kickB (r, { .3, 520, .008, 16, .14, .12, .6, 4200 });
        case 2:  return g.rawKick (r);
        case 3:  return g.kickB (r, { .45, 190, .035, 1.6, .02, .4, .25, 9000, .25 });
        case 4:  return g.clapS();
        case 5:  return g.snare();
        case 6:  return g.rim();
        case 7:  return g.hatC();
        case 8:  return g.metal (.45, .13, 6000, .8);
        case 9:  return g.metal (1.2, .4, 5000, .3);
        case 10: return g.tek (r, bpm);
        case 11: return g.revBass (r, bpm);
        case 12: return g.wobble (r, bpm);
        case 13: return g.growl (r, bpm);
        case 14: return g.reese (r, bpm);
        case 15: return g.chug (r);
        case 16: return g.screech (r);
        case 17: return g.hoover (r);
        case 18: return g.stab (r);
        case 19: return g.thallChord (r);
        case 20: return g.impact();
        case 21: return g.metal (2.6, .8, 4500, 1);
        case 22: return g.sweep (16 * 60 / bpm / 4, true);
        case 23: return g.sweep (16 * 60 / bpm / 4, false);
        case 24: return g.vacuum (bpm);
        case 25: return g.subdrop();
    }
    return {};
}
}
