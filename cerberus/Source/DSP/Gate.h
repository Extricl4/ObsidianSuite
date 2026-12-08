#pragma once
// =============================================================================
//  Noise gate, tuned for bass. Same design as the Obsidian guitar gate
//  (plugin/Source/DSP/Sections.h), with a detector for bass:
//   - listens to 35 Hz .. 2.5 kHz (no hum below, no string squeak above)
//   - each peak is held 22 ms: a low B (31 Hz) rectified peaks every ~16 ms,
//     so a held low note never reads as stopped between its own peaks
//  Opens at the threshold. A note that just fell under it may fade up to 10 dB
//  further before the gate starts closing; that grace shrinks to 3 dB over the
//  next 0.8 s, so hum or hiss sitting just under the threshold is shut too.
//  A stop (mute) closes in ~10 ms, a slowly fading note waits 150 ms; the fade
//  follows how fast the note itself was dying. Starts closed.
//  The engine runs the detector on the input and applies the gain at the end
//  of the bands, which are later by the oversampling's latency: the gate sees
//  every note ~1.4 ms early and never clips the pick attack.
// =============================================================================
#include "Core.h"
#include <atomic>
#include <array>

namespace cerb::dsp
{
class NoiseGate
{
public:
    static constexpr float kHystDb = 10.f, kHystMinDb = 3.f, kHystShrinkS = 0.8f;
    static constexpr float kNoiseMarginDb = 6.f;
    static constexpr float kSwellDb = 4.f;
    static constexpr float kFloorDb = -100.f;
    static constexpr float kMinRate = 60.f, kMaxRate = 4000.f;
    static constexpr float kStopRate = 150.f;

    void prepare (double s)
    {
        sr = (float) s;
        hp.set (Biquad::HP, s, 35.f, 0.6f); lp.set (Biquad::LP, s, 2500.f, 0.707f);
        envRel = std::exp (-1.f / (0.0015f * sr)); peakHoldLen = juce::jmax (1, (int) (0.022f * sr));
        levK = 1.f - std::exp (-1.f / (0.010f * sr));
        noiseDown = 1.f - std::exp (-1.f / (0.100f * sr)); noiseUp = 1.f - std::exp (-1.f / (0.4f * sr));
        attack = std::exp (-1.f / (0.0005f * sr));
        bypassRamp = std::exp (-1.f / (0.004f * sr));
        holdShort = juce::jmax (1, (int) (0.012f * sr)); holdLong = juce::jmax (1, (int) (0.150f * sr));
        histStep = juce::jmax (1, (int) (0.005f * sr));
        shrink = (kHystDb - kHystMinDb) / (kHystShrinkS * sr);
        reset();
    }
    void reset()
    {
        hp.reset(); lp.reset(); env = 0.f; peakHold = 0; levS = -120.f; noiseDb = -120.f;
        state = Closed; gain = 0.f; gainDb = kFloorDb; hold = -1; histTick = histPos = 0; hist.fill (-120.f); hyst = kHystDb; settle = 0;
    }

    /** Reads x, writes the gate's gain for each sample (x itself is not changed). */
    void computeGain (const float* x, float* g, int n, float threshDb, bool enabled)
    {
        const float openTh = threshDb;
        for (int i = 0; i < n; ++i)
        {
            const float sc = std::abs (lp.process (hp.process (x[i])));
            if (sc >= env) { env = sc; peakHold = peakHoldLen; }
            else if (peakHold > 0) --peakHold;
            else env = juce::jmax (sc, env * envRel);
            const float l = 20.f * std::log10 (env + 1.0e-9f);
            levS += (l - levS) * levK;
            hyst = l >= openTh ? kHystDb : std::max (kHystMinDb, hyst - shrink);
            const float closeTh = juce::jmax (openTh - hyst, juce::jmin (noiseDb + kNoiseMarginDb, openTh - kHystMinDb));
            if (++histTick >= histStep) { histTick = 0; hist[(size_t) histPos] = levS; histPos = (histPos + 1) % kHist; }

            if (! enabled)
            {
                state = Open; hold = -1;
                gain = 1.f + (gain - 1.f) * bypassRamp;
                g[i] = gain; continue;
            }
            switch (state)
            {
                case Open:
                    if (l >= closeTh) hold = -1;
                    else
                    {
                        if (hold < 0) hold = fallRate (l) > kStopRate ? holdShort : holdLong;
                        if (--hold <= 0) startRelease (l);
                    }
                    break;
                case Release:
                    if (l > openTh || l > closeTh + kSwellDb) open();
                    break;
                case Closed:
                    if (l > openTh) open();
                    else if (noiseDb <= -119.f) { if (++settle > peakHoldLen + histStep) noiseDb = l; }   // first reading, once the detector has settled
                    else noiseDb += (l - noiseDb) * (l < noiseDb ? noiseDown : noiseUp);
                    break;
            }
            if (state == Open) gain = 1.f + (gain - 1.f) * attack;
            else
            {
                gainDb -= relStep * (1.f - gainDb / 15.f);
                if (gainDb <= kFloorDb) { gainDb = kFloorDb; state = Closed; gain = 0.f; }
                else gain = std::exp (gainDb * 0.11512925f);
            }
            g[i] = gain;
        }
    }

private:
    enum State { Open, Release, Closed };
    static constexpr int kHist = 16;

    void open() { state = Open; hold = -1; }
    float fallRate (float now) const
    {
        float top = now; for (float h : hist) top = std::max (top, h);
        return (top - now) / ((float) kHist * (float) histStep / sr);
    }
    void startRelease (float now)
    {
        relStep = juce::jlimit (kMinRate, kMaxRate, 2.f * fallRate (now)) / sr;
        gainDb = gain > 1.0e-5f ? 20.f * std::log10 (gain) : kFloorDb;
        state = Release;
    }

    float sr = 48000.f;
    Biquad hp, lp;
    int peakHold = 0, peakHoldLen = 1056;
    float env = 0, envRel = 0, levS = -120, levK = 0, noiseDb = -120, noiseDown = 0, noiseUp = 0;
    float attack = 0, bypassRamp = 0, gain = 0, gainDb = kFloorDb, relStep = 0, hyst = kHystDb, shrink = 0;
    State state = Closed;
    int settle = 0, hold = -1, holdShort = 576, holdLong = 7200, histStep = 240, histTick = 0, histPos = 0;
    std::array<float, kHist> hist {};
};
} // namespace cerb::dsp
