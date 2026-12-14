#pragma once
/*  Obsidian Synth · the output: WIDTH (mid / side; above 100% only the side above 150 Hz widens), then the preview's
    glue compressor (-12 dB, 3:1, 30 dB knee) and safety limiter (-2 dB, 20:1), then a soft clip that never passes 0 dBFS.
    A last guard: anything that isn't a finite number is silenced (and reported, so the engine can be reset).         */
#include "Prims.h"
#include "Dynamics.h"

namespace obs
{
class Output
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        wHp.sr = sr; wHp.set (WABiquad::HP, 150, 20.0 * std::log10 (.6)); wHp.reset();
        comp.set (sr, -12, 30, 3, .003, .25);
        lim.set (sr, -2, 0, 20, .002, .12);
        side = 1; sideHi = 0;
    }
    void reset() noexcept { wHp.reset(); comp.reset(); lim.reset(); }
    /** in place; returns false if something wasn't a number (those samples are silenced) */
    bool process (float widthPct, float* L, float* R, int n) noexcept
    {
        const double w = widthPct / 100.0, sT = std::min (1.0, w), hT = std::max (0.0, w - 1), k = tcCoef (.03, sr);
        static const double norm = 1.0 / std::tanh (1.15);
        bool ok = true;
        for (int s = 0; s < n; ++s)
        {
            side += (sT - side) * k; sideHi += (hT - sideHi) * k;
            double l = L[s], r = R[s];
            if (! finite (l) || ! finite (r)) { ok = false; l = r = 0; }
            const double mid = (l + r) * .5, sd = (l - r) * .5, hi = wHp.process (sd);
            const double sw = sd * side + hi * sideHi;
            float a = (float) (mid + sw), c = (float) (mid - sw);
            comp.process (a, c);
            lim.process (a, c);
            L[s] = (float) (std::tanh (clampd (a, -1, 1) * 1.15) * norm * .98);
            R[s] = (float) (std::tanh (clampd (c, -1, 1) * 1.15) * norm * .98);
        }
        if (! ok) reset();
        return ok;
    }

private:
    double sr = 48000, side = 1, sideHi = 0;
    WABiquad wHp; WACompressor comp, lim;
};
} // namespace obs
