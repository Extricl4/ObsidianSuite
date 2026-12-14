#pragma once
// =============================================================================
//  The output stage. In the Suite, AETHER sits well under a guitar (scenes are
//  levelled to about -30 LUFS); as an instrument it should sit where a pad does
//  in a mix (about -18 LUFS), so it gets +12 dB here, then a smooth peak limiter
//  (fast attack, slow release, about -1 dBFS) so loud worlds never clip.
// =============================================================================
#include "DSP/DspCore.h"

namespace obs::amb
{
class OutputStage
{
public:
    static constexpr float kMakeupDb = 12.f, kCeiling = 0.85f, kTop = 0.95f;     // limits at -1.4 dBFS, never past -0.45 dBFS
    void prepare (double sr)
    {
        att = std::exp (-1.f / (0.0008f * (float) sr)); rel = std::exp (-1.f / (0.25f * (float) sr));
        makeup = obs::dsp::dbToGain (kMakeupDb); reset();
    }
    void reset() { env = 0.f; }
    void process (float* l, float* r, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            float a = l[i] * makeup, b = r[i] * makeup;
            const float pk = std::max (std::abs (a), std::abs (b));
            env = pk > env ? pk + att * (env - pk) : pk + rel * (env - pk);
            const float g = env > kCeiling ? kCeiling / env : 1.f;
            a *= g; b *= g;
            // whatever the follower is too slow for: a soft knee above the ceiling (never past 0 dBFS)
            l[i] = soft (a); r[i] = soft (b);
        }
    }
    float reductionDb() const { return env > kCeiling ? obs::dsp::gainToDb (kCeiling / env) : 0.f; }
private:
    static inline float soft (float x)
    {
        const float a = std::abs (x);
        return a <= kCeiling ? x : std::copysign (kCeiling + (kTop - kCeiling) * obs::dsp::fastTanh ((a - kCeiling) / (kTop - kCeiling)), x);
    }
    float att = 0.9f, rel = 0.9999f, env = 0.f, makeup = 4.f;
};
} // namespace obs::amb
