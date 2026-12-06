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
constexpr float kDefaultR = 0.3945f;     // the default mic position (0.34, -0.2), as a distance from the centre
constexpr float kDefaultDist = 0.2f;

inline float hpdB (float f, float c, int o) { return -10.f * std::log10 (1.f + std::pow (c / std::max (f, 1.f), 2.f * o)); }
inline float lpdB (float f, float c, int o) { return -10.f * std::log10 (1.f + std::pow (std::max (f, 1.f) / c, 2.f * o)); }
inline float bell (float f, float c, float g, float bw) { const float l = std::log2 (std::max (f, 1.f) / c); return g * std::exp (-l * l / (2.f * bw * bw)); }
inline float radius (const Spec& s) { return std::min (1.f, std::hypot (s.posX, s.posY)); }
inline float distDb (float f, float d) { return bell (f, 110.f, (1.f - d) * 4.f, .7f) - d * 2.f; }   // proximity: close = more low end
const Mic& micOf (const Spec& s) { return kMics[juce::jlimit (0, kNumMics - 1, s.mic)]; }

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
