#pragma once
// =============================================================================
//  CERBERUS · the spectrum the page draws behind the bands.
//  The audio thread drops the output into a ring (no locks, no allocation);
//  the window reads the newest ~170 ms (8192 samples at 48 kHz, 32768 at 192 kHz:
//  the same low-end detail at every rate) ~30 times a second, and turns them
//  into 180 levels on the page's own frequency grid (14 Hz .. 9.5 kHz, log
//  spaced, ui/Main.dc.html: FMIN, FMAX, NP), in dB re full scale (a full-scale
//  sine reads 0 dB). Peaks rise at once and fall 45 dB a second.
// =============================================================================
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <array>
#include <vector>

namespace cerb
{
class SpectrumTap
{
public:
    static constexpr int kRing = 1 << 16;
    void push (const float* x, int n)
    {
        int w = write.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i) { ring[(size_t) w] = x[i]; w = (w + 1) & (kRing - 1); }
        write.store (w, std::memory_order_release);
    }
    /** Copies the newest n samples (n <= kRing / 2). */
    void latest (float* out, int n) const
    {
        const int w = write.load (std::memory_order_acquire);
        for (int i = 0; i < n; ++i) out[i] = ring[(size_t) ((w - n + i) & (kRing - 1))];
    }
private:
    std::vector<float> ring = std::vector<float> ((size_t) kRing, 0.f);   // on the heap: a plugin object stays small
    std::atomic<int> write { 0 };
};

class SpectrumView
{
public:
    static constexpr int kPoints = 180;
    static constexpr float kFMin = 14.f, kFMax = 9500.f;

    SpectrumView() { level.fill (-120.f); }

    /** Reads the tap and updates the 180 levels (dB). */
    const std::array<float, kPoints>& update (const SpectrumTap& tap, double sr)
    {
        const int order = sr > 150000.0 ? 15 : (sr > 75000.0 ? 14 : 13);
        if (fft == nullptr || order != fftOrder) setOrder (order);
        const int kSize = 1 << fftOrder;
        tap.latest (data.data(), kSize);
        for (int i = 0; i < kSize; ++i) data[(size_t) i] *= window[(size_t) i];
        std::fill (data.begin() + kSize, data.end(), 0.f);
        fft->performFrequencyOnlyForwardTransform (data.data(), true);
        const double df = sr / kSize;
        const double r = std::pow ((double) kFMax / kFMin, 1.0 / (kPoints - 1)), half = std::sqrt (r);
        for (int p = 0; p < kPoints; ++p)
        {
            const double f = kFMin * std::pow (r, p);
            const double lo = f / half, hi = f * half;
            int k0 = (int) std::floor (lo / df), k1 = (int) std::ceil (hi / df);
            k0 = juce::jlimit (1, kSize / 2 - 1, k0); k1 = juce::jlimit (1, kSize / 2 - 1, k1);
            float m = 0.f;
            if (k1 - k0 >= 2) for (int k = k0; k <= k1; ++k) m = std::max (m, data[(size_t) k]);
            else
            {
                const double x = f / df; const int k = juce::jlimit (1, kSize / 2 - 2, (int) x); const float t = (float) (x - k);
                m = data[(size_t) k] * (1.f - t) + data[(size_t) k + 1] * t;
            }
            const float dB = 20.f * std::log10 (std::max (1.0e-7f, m * norm));
            level[(size_t) p] = std::max (dB, level[(size_t) p] - 1.5f);
        }
        return level;
    }
private:
    void setOrder (int order)
    {
        fftOrder = order; fft = std::make_unique<juce::dsp::FFT> (order);
        const int n = 1 << order;
        window.resize ((size_t) n);
        double sum = 0;
        for (int i = 0; i < n; ++i)
        {
            window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (n - 1));
            sum += window[(size_t) i];
        }
        norm = (float) (2.0 / sum);
        data.assign ((size_t) n * 2, 0.f);
    }
    std::unique_ptr<juce::dsp::FFT> fft; int fftOrder = 0;
    std::vector<float> window, data;
    std::array<float, kPoints> level {};
    float norm = 1.f;
};
} // namespace cerb
