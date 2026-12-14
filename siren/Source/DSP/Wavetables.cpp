#include "Wavetables.h"
#include "Prims.h"
#include <complex>
#include <mutex>

namespace obs
{
std::vector<float> Wavetables::data;
std::array<Wavetables::Table, Wavetables::WAVES * Wavetables::SHAPES> Wavetables::tables;
std::atomic<bool> Wavetables::ready { false };

static inline double frac (double x) { return x - std::floor (x); }

double Wavetables::waveAt (int w, double ph, double shape) noexcept
{
    const double s = shape / 100.0;
    switch (w)
    {
        case 0: { const double a = 1 - 2 * ph, b = 1 - 2 * frac (ph + .5 * s); return (1 - .5 * s) * a + .5 * s * b; }
        case 1: { const double pw = .5 - .45 * s; return ph < pw ? 1.0 : -1.0; }
        case 2: { const double t = ph < .5 ? 4 * ph - 1 : 3 - 4 * ph; return std::sin (kPi / 2 * t * (1 + 3 * s)); }
        default: { double y = 0; for (int i = 0; i < 3; ++i) y = std::sin (kTau * ph + s * 2.2 * y); return y; }
    }
}

namespace
{
using cd = std::complex<double>;
/* in-place radix-2 FFT; sign -1: forward, +1: inverse (unscaled) */
void fft (std::vector<cd>& a, int sign)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = sign * kTau / (double) len;
        const cd wl (std::cos (ang), std::sin (ang));
        for (size_t i = 0; i < n; i += len)
        {
            cd w (1);
            for (size_t k = 0; k < len / 2; ++k)
            {
                const cd u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v; a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}
constexpr int pointsFor (int harmonics) { return std::max (512, harmonics * (harmonics >= 256 ? 8 : 16)); }

/* the shape's harmonics: x(ph) = sum a[k] cos(2 pi k ph) + b[k] sin(2 pi k ph), k = 1..H0 (no DC, like PeriodicWave) */
void harmonicsOf (int w, double shape, std::vector<double>& a, std::vector<double>& b)
{
    const int H = Wavetables::H0;
    a.assign ((size_t) H + 1, 0.0); b.assign ((size_t) H + 1, 0.0);
    const double s = shape / 100.0;
    if (w == 0)            // saw + an offset saw (exact)
    {
        const double d = .5 * s;
        for (int k = 1; k <= H; ++k)
        {
            const double g = 2.0 / (kPi * k);
            a[(size_t) k] = .5 * s * g * std::sin (kTau * k * d);
            b[(size_t) k] = (1 - .5 * s) * g + .5 * s * g * std::cos (kTau * k * d);
        }
        return;
    }
    if (w == 1)            // pulse (exact)
    {
        const double pw = .5 - .45 * s;
        for (int k = 1; k <= H; ++k)
        {
            a[(size_t) k] = 2.0 * std::sin (kTau * k * pw) / (kPi * k);
            b[(size_t) k] = 2.0 * (1 - std::cos (kTau * k * pw)) / (kPi * k);
        }
        return;
    }
    // the folded triangle and the feedback-FM sine are smooth or nearly: sampled finely and taken apart
    const int NS = 16384;
    std::vector<cd> x ((size_t) NS);
    for (int i = 0; i < NS; ++i) x[(size_t) i] = Wavetables::waveAt (w, (i + .5) / NS, shape);
    fft (x, -1);
    for (int k = 1; k <= H; ++k)
    {
        // undo the half-sample offset of the sampling points
        const cd z = x[(size_t) k] * std::polar (1.0, kPi * k / NS);
        a[(size_t) k] = 2.0 * z.real() / NS; b[(size_t) k] = -2.0 * z.imag() / NS;
    }
}
} // namespace

void Wavetables::build()
{
    static std::mutex m;
    std::lock_guard<std::mutex> lock (m);
    if (ready.load()) return;
    size_t perTable = 0;
    for (int L = 0; L < LEVELS; ++L) perTable += (size_t) pointsFor (harmonics (L)) + 1;
    data.assign (perTable * WAVES * SHAPES, 0.f);
    std::vector<double> a, b; std::vector<cd> z;
    for (int w = 0; w < WAVES; ++w)
        for (int si = 0; si < SHAPES; ++si)
        {
            harmonicsOf (w, si * 5.0, a, b);
            float* dst = data.data() + perTable * (size_t) (w * SHAPES + si);
            Table& tb = tables[(size_t) (w * SHAPES + si)];
            double norm = 1.0;
            for (int L = 0; L < LEVELS; ++L)
            {
                const int n = pointsFor (harmonics (L)), H = harmonics (L);
                z.assign ((size_t) n, cd (0));
                for (int k = 1; k <= H; ++k) z[(size_t) k] = cd (a[(size_t) k], -b[(size_t) k]);
                fft (z, +1);
                if (L == 0)        // normalise like a PeriodicWave: the full table's peak is 1 (the same gain for every level)
                {
                    double peak = 1e-9; for (int i = 0; i < n; ++i) peak = std::max (peak, std::abs (z[(size_t) i].real()));
                    norm = 1.0 / peak;
                }
                for (int i = 0; i < n; ++i) dst[i] = (float) (z[(size_t) i].real() * norm);
                dst[n] = dst[0];
                tb.level[L] = { dst, n };
                dst += n + 1;
            }
        }
    ready.store (true);
}

const Wavetables::Table& Wavetables::get (int wave, int shapeIndex) noexcept
{
    wave = std::max (0, std::min (WAVES - 1, wave));
    shapeIndex = std::max (0, std::min (SHAPES - 1, shapeIndex));
    return tables[(size_t) (wave * SHAPES + shapeIndex)];
}

void Wavetables::pick (double f, double sr, int& a, int& b, float& wb) noexcept
{
    // x: the (fractional) level whose highest harmonic sits exactly at 0.45 sr
    const double x = std::log2 (std::max (1e-3, f) * H0 / (0.45 * sr));
    if (x <= 0) { a = 0; b = 0; wb = 0; return; }
    const int c = (int) std::ceil (x);
    if (c >= LEVELS) { a = b = LEVELS - 1; wb = 0; return; }
    a = c; b = c - 1;
    // level c-1's top harmonic is at 0.45 sr * 2^(x - (c-1)): under Nyquist while that is < 0.5 / 0.45 (the first 15%)
    const double over = x - (c - 1);
    wb = (float) std::max (0.0, 1.0 - over / 0.15);
}
} // namespace obs
