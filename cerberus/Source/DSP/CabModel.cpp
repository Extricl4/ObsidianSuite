#include "CabModel.h"
#include <complex>
#include <cmath>
#include <algorithm>

namespace cerb::cab
{
namespace
{
struct Cab { float lo, lp, bf, bg, md, pr; };
// lo: low roll-off, lp: top roll-off, bf/bg: cone resonance Hz/dB, md: mids around 650 Hz, pr: presence dB
const Cab kCabs[kNumCabs] = {
    { 45.f, 4200.f,  90.f, 2.5f, -1.5f,  1.5f },   // Classic 8x10
    { 55.f, 3600.f, 120.f, 2.0f,  1.5f,  0.5f },   // Vintage 4x10
    { 40.f, 5600.f,  80.f, 1.5f, -2.5f,  3.0f },   // Modern 2x12
    { 32.f, 2600.f,  70.f, 3.5f, -1.0f, -2.0f },   // Deep 1x15
    { 85.f, 5200.f, 130.f, 1.0f, -4.0f,  4.0f },   // Guitar 4x12
    { 38.f, 4800.f,  85.f, 2.2f, -2.0f,  2.5f },   // Obsidian 6x10
};
struct Mic { float lp, pr, bg; };
const Mic kMics[kNumMics] = {
    { 1.00f,  0.0f,  0.0f },   // Dynamic Classic
    { 1.10f,  2.5f, -0.5f },   // Dynamic Bright
    { 1.25f,  1.5f,  0.5f },   // Condenser Large
    { 1.35f,  3.0f, -1.0f },   // Condenser Small
    { 0.75f, -3.0f,  1.5f },   // Ribbon Warm
    { 0.65f, -4.5f,  2.0f },   // Ribbon Dark
};
/** What makes a drawn cab sound like a recorded one: how the box is built. */
struct Body
{
    float port;         // port tuning (Hz); 0 = sealed
    float dims[3];      // inside height, width, depth (m): the box's standing waves
    float spacing;      // centre-to-centre distance of neighbouring speakers (m); 0 = a single speaker
    unsigned seed;      // which cone: where its break-up peaks and dips land
};
const Body kBody[kNumCabs] = {
    {  0.f, { 1.22f, 0.60f, 0.48f }, 0.27f, 0x8a10u },   // Classic 8x10: sealed, tall
    { 52.f, { 0.58f, 0.58f, 0.40f }, 0.27f, 0x4a10u },   // Vintage 4x10: ported
    { 46.f, { 0.72f, 0.44f, 0.40f }, 0.33f, 0x2c12u },   // Modern 2x12: ported
    { 38.f, { 0.68f, 0.56f, 0.46f }, 0.00f, 0x1f15u },   // Deep 1x15: ported, one big cone
    {  0.f, { 0.74f, 0.74f, 0.34f }, 0.31f, 0x4c12u },   // Guitar 4x12: closed back
    { 42.f, { 0.98f, 0.60f, 0.46f }, 0.27f, 0x6a10u },   // Obsidian 6x10: ported
};

constexpr float kDefaultR = 0.3945f;     // the default mic position (0.34, -0.2), as a distance from the centre
constexpr float kDefaultDist = 0.2f;

inline float hpdB (float f, float c, int o) { return -10.f * std::log10 (1.f + std::pow (c / std::max (f, 1.f), 2.f * o)); }
inline float lpdB (float f, float c, int o) { return -10.f * std::log10 (1.f + std::pow (std::max (f, 1.f) / c, 2.f * o)); }
inline float bell (float f, float c, float g, float bw) { const float l = std::log2 (std::max (f, 1.f) / c); return g * std::exp (-l * l / (2.f * bw * bw)); }
inline float radius (const Spec& s) { return std::min (1.f, std::hypot (s.posX, s.posY)); }
inline float distDb (float f, float d) { return bell (f, 110.f, (1.f - d) * 4.f, .7f) - d * 2.f; }   // proximity: close = more low end
const Mic& micOf (const Spec& s) { return kMics[juce::jlimit (0, kNumMics - 1, s.mic)]; }

/** A direct sound plus one quieter, later copy of itself (a > 0: how loud, above fc it fades out):
    the ripple that leaves in the spectrum (dB). Minimum-phase, so the IR gets the echo back. */
inline float echoDb (float f, float delayMs, float a, float fc)
{
    const float af = a / std::sqrt (1.f + (f / fc) * (f / fc));
    const float c = std::cos (juce::MathConstants<float>::twoPi * f * delayMs * 0.001f);
    return 10.f * std::log10 (std::max (1.0e-4f, 1.f + af * af + 2.f * af * c));
}

/** The details a real cab adds on top of its tone curve (dB): the port or the sealed box's low end,
    the box's standing waves, the cone breaking up (narrow peaks and dips above ~1 kHz, different on
    every cab and wherever the mic points), the neighbouring speakers and the reflection off the
    floor/baffle that arrives later the further away the mic is. */
float realismDb (int cab, const Spec& s, float f, float lp)
{
    const auto& b = kBody[cab];
    const float r = radius (s), d = juce::jlimit (0.f, 1.f, s.dist);
    float db = 0.f;
    // low end: a ported cab digs deeper, then falls off steeply below the port (and rings a little)
    if (b.port > 0.f) db += hpdB (f, b.port * 0.9f, 4) - hpdB (f, kCabs[cab].lo, 2) + bell (f, b.port * 1.12f, 1.8f, .22f);
    else              db += bell (f, kCabs[cab].lo * 1.6f, 1.0f, .35f);
    // standing waves inside the box (damped by the stuffing: small, narrow)
    for (float L : b.dims)
        for (int m = 1; m <= 2; ++m)
            db += bell (f, 343.f / (2.f * L) * (float) m, m == 1 ? 1.3f : 0.7f, .07f);
    // cone break-up: a seeded set of narrow peaks and dips. Strongest at the centre of the cone,
    // and they move a little with the mic, like on a real speaker.
    unsigned x = b.seed * 2654435761u + 12345u;
    auto rnd = [&x] { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float) (x & 0xffffff) / (float) 0x1000000; };
    const float top = std::min (9000.f, lp * 1.6f), lo = 850.f;
    const float amount = 1.25f - 0.65f * r;
    constexpr int kPeaks = 14;
    for (int i = 0; i < kPeaks; ++i)
    {
        const float t = ((float) i + 0.15f + 0.7f * rnd()) / (float) kPeaks;
        const float wob = 1.f + 0.035f * (s.posX * std::cos (2.1f * (float) i) + s.posY * std::sin (1.7f * (float) i));
        const float fc = lo * std::pow (top / lo, t) * wob;
        const bool dip = rnd() < 0.38f;
        const float g = (dip ? -(1.5f + 3.5f * rnd()) : (1.2f + 3.8f * rnd())) * amount;
        db += bell (f, fc, g, .035f + .05f * rnd());
    }
    // the speakers next to the one being miked, and the floor/baffle reflection (later and louder when far)
    if (b.spacing > 0.f) db += echoDb (f, b.spacing / 343.f * 1000.f, 0.22f, 1200.f);
    db += echoDb (f, 0.35f + 2.4f * d, 0.10f + 0.28f * d, 2500.f);
    return db;
}

// ---------------------------------------------------------------- a small double-precision FFT
using cd = std::complex<double>;
void fft (std::vector<cd>& a, bool inverse)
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
        const double ang = 2.0 * juce::MathConstants<double>::pi / (double) len * (inverse ? 1.0 : -1.0);
        const cd wl (std::cos (ang), std::sin (ang));
        for (size_t i = 0; i < n; i += len)
        {
            cd w (1.0);
            for (size_t k = 0; k < len / 2; ++k)
            {
                const cd u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v; a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    if (inverse) for (auto& x : a) x /= (double) n;
}
size_t fftSizeFor (double sr) { return sr <= 50000.0 ? 16384 : (sr <= 100000.0 ? 32768 : 65536); }

/** Convolution of two (short) signals via the FFT. */
std::vector<float> convolve (const std::vector<float>& a, const std::vector<float>& b)
{
    if (a.empty() || b.empty()) return {};
    const size_t outLen = a.size() + b.size() - 1;
    size_t n = 1; while (n < outLen) n <<= 1;
    std::vector<cd> A (n), B (n);
    for (size_t i = 0; i < a.size(); ++i) A[i] = a[i];
    for (size_t i = 0; i < b.size(); ++i) B[i] = b[i];
    fft (A, false); fft (B, false);
    for (size_t i = 0; i < n; ++i) A[i] *= B[i];
    fft (A, true);
    std::vector<float> out (outLen);
    for (size_t i = 0; i < outLen; ++i) out[i] = (float) A[i].real();
    return out;
}

/** Average power gain of an IR between lo and hi Hz (linear), for level matching. */
double bandGain (const std::vector<float>& h, double sr, double lo, double hi)
{
    size_t n = 1; while (n < h.size() * 2 || n < 8192) n <<= 1;
    std::vector<cd> H (n);
    for (size_t i = 0; i < h.size(); ++i) H[i] = h[i];
    fft (H, false);
    double sum = 0; int cnt = 0;
    // average on a log-frequency grid, so each octave counts the same
    for (int i = 0; i < 64; ++i)
    {
        const double f = lo * std::pow (hi / lo, i / 63.0);
        const size_t k = (size_t) std::lround (f * (double) n / sr);
        if (k == 0 || k >= n / 2) continue;
        sum += std::norm (H[k]); ++cnt;
    }
    return cnt > 0 ? std::sqrt (sum / cnt) : 1.0;
}

struct BuiltinCtx { int cab; const Spec* s; };
float builtinThunk (const void* c, float f) { auto* x = static_cast<const BuiltinCtx*> (c); return builtinDb (x->cab, *x->s, f); }
float correctionThunk (const void* c, float f) { return userCorrectionDb (*static_cast<const Spec*> (c), f); }

std::vector<float> slotIR (int cab, const std::vector<float>* user, const Spec& s, double sr)
{
    const size_t n = fftSizeFor (sr);
    if (user != nullptr && ! user->empty())
    {
        auto corr = minimumPhase (&correctionThunk, &s, sr, (int) (n / 8));
        auto out = convolve (*user, corr);
        const size_t maxLen = (size_t) (sr * 2.0);        // never longer than 2 s
        if (out.size() > maxLen) out.resize (maxLen);
        return out;
    }
    BuiltinCtx ctx { juce::jlimit (0, kNumCabs - 1, cab), &s };
    return minimumPhase (&builtinThunk, &ctx, sr, (int) (n / 4));
}
} // namespace

float builtinDb (int cab, const Spec& s, float f)
{
    cab = juce::jlimit (0, kNumCabs - 1, cab);
    return toneDb (cab, s, f) + realismDb (cab, s, f, kCabs[cab].lp * (1.3f - .7f * radius (s)) * micOf (s).lp);
}

float toneDb (int cab, const Spec& s, float f)
{
    const auto& c = kCabs[juce::jlimit (0, kNumCabs - 1, cab)];
    const auto& m = micOf (s);
    const float r = radius (s);
    return hpdB (f, c.lo, 2) + lpdB (f, c.lp * (1.3f - .7f * r) * m.lp, 3)
         + bell (f, c.bf, c.bg + m.bg, .55f) + bell (f, 650.f, c.md, .7f)
         + bell (f, 2600.f * (1.25f - .35f * r), c.pr + m.pr + 2.5f * (1.f - r), .45f)
         + distDb (f, s.dist);
}

float userCorrectionDb (const Spec& s, float f)
{
    const auto& m = micOf (s);
    const float r = radius (s), r0 = kDefaultR;
    return (lpdB (f, 9000.f * (1.3f - .7f * r) * m.lp, 2) - lpdB (f, 9000.f * (1.3f - .7f * r0), 2))
         + (bell (f, 2600.f * (1.25f - .35f * r), m.pr + 2.5f * (1.f - r), .45f) - bell (f, 2600.f * (1.25f - .35f * r0), 2.5f * (1.f - r0), .45f))
         + bell (f, 90.f, m.bg, .55f)
         + (distDb (f, s.dist) - distDb (f, kDefaultDist));
}

std::vector<float> resample (const std::vector<float>& x, double fromRate, double toRate)
{
    if (x.empty() || fromRate <= 0 || toRate <= 0) return {};
    if (std::abs (fromRate - toRate) < 0.5) return x;
    const double ratio = toRate / fromRate;                              // output samples per input sample
    const size_t outLen = (size_t) std::max (1.0, std::floor ((double) x.size() * ratio));
    const double fc = 0.47 * std::min (1.0, ratio);                      // cut-off, cycles per input sample
    const double reach = 24.0 / std::min (1.0, ratio);                   // kernel half-width, input samples
    // Kaiser window (beta 8, ~-80 dB side lobes), tabulated
    constexpr int kTab = 4096;
    static const std::vector<double> win = []
    {
        auto bessel0 = [] (double v) { double sum = 1, t = 1; for (int k = 1; k < 40; ++k) { t *= (v / (2 * k)) * (v / (2 * k)); sum += t; } return sum; };
        std::vector<double> w (kTab + 2);
        const double beta = 8.0, i0b = bessel0 (beta);
        for (int i = 0; i <= kTab + 1; ++i) { const double u = std::min (1.0, (double) i / kTab); w[(size_t) i] = bessel0 (beta * std::sqrt (1.0 - u * u)) / i0b; }
        return w;
    }();
    std::vector<float> y (outLen, 0.f);
    const double pi = juce::MathConstants<double>::pi;
    for (size_t o = 0; o < outLen; ++o)
    {
        const double c = (double) o / ratio;                             // where this output sample sits in the input
        const int i0 = std::max (0, (int) std::ceil (c - reach)), i1 = std::min ((int) x.size() - 1, (int) std::floor (c + reach));
        double acc = 0;
        for (int i = i0; i <= i1; ++i)
        {
            const double t = (double) i - c, u = std::abs (t) / reach * kTab;
            const int k = (int) u; const double fr = u - k;
            const double w = win[(size_t) k] + fr * (win[(size_t) k + 1] - win[(size_t) k]);
            const double arg = pi * 2.0 * fc * t;
            acc += (double) x[(size_t) i] * 2.0 * fc * (std::abs (arg) < 1e-12 ? 1.0 : std::sin (arg) / arg) * w;
        }
        y[o] = (float) (acc / ratio);       // an IR is a density: more samples per second, each one smaller (same gain)
    }
    return y;
}

std::vector<float> minimumPhase (float (*magDb) (const void*, float), const void* ctx, double sr, int len)
{
    const size_t n = fftSizeFor (sr);
    len = juce::jlimit (16, (int) n / 2, len);
    std::vector<cd> X (n);
    const double ln10 = std::log (10.0) / 20.0;
    for (size_t k = 0; k <= n / 2; ++k)
    {
        const float f = (float) ((double) k * sr / (double) n);
        const double m = juce::jlimit (-120.0, 40.0, (double) magDb (ctx, std::max (f, 2.f)));
        X[k] = m * ln10;
        if (k > 0 && k < n / 2) X[n - k] = X[k];
    }
    fft (X, true);                                       // real cepstrum
    std::vector<cd> c (n);
    c[0] = X[0].real();
    for (size_t i = 1; i < n / 2; ++i) c[i] = 2.0 * X[i].real();
    c[n / 2] = X[n / 2].real();
    fft (c, false);
    for (auto& v : c) v = std::exp (v);                  // minimum-phase spectrum
    fft (c, true);
    std::vector<float> h ((size_t) len);
    const int fade = len / 5;
    for (int i = 0; i < len; ++i)
    {
        float w = 1.f;
        if (i >= len - fade) w = 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * (float) (i - (len - fade)) / (float) fade);
        h[(size_t) i] = (float) c[(size_t) i].real() * w;
    }
    return h;
}

juce::AudioBuffer<float> build (const Spec& s, double sr)
{
    const float b = juce::jlimit (0.f, 1.f, s.blend);
    std::vector<float> a, bb;
    if (b < 0.999f) a = slotIR (s.irA, s.userA, s, sr);
    if (b > 0.001f) bb = slotIR (s.irB, s.userB, s, sr);
    // level-match each slot first, so BLEND mixes two equally loud cabs
    auto norm = [sr] (std::vector<float>& h)
    {
        if (h.empty()) return;
        const double g = bandGain (h, sr, 60.0, 1000.0);
        if (g > 1.0e-6) for (auto& x : h) x = (float) (x / g);
    };
    norm (a); norm (bb);
    const size_t len = std::max (a.size(), bb.size());
    juce::AudioBuffer<float> out (1, (int) std::max<size_t> (len, 1));
    out.clear();
    auto* w = out.getWritePointer (0);
    for (size_t i = 0; i < a.size(); ++i)  w[i] += (1.f - b) * a[i];
    for (size_t i = 0; i < bb.size(); ++i) w[i] += b * bb[i];
    // and the mix once more (two different cabs can partly cancel)
    std::vector<float> mix (w, w + len);
    const double g = bandGain (mix, sr, 60.0, 1000.0);
    if (g > 1.0e-6) out.applyGain ((float) (1.0 / g));
    return out;
}
} // namespace cerb::cab
