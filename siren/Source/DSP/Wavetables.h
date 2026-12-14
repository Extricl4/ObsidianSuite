#pragma once
/*  Obsidian Synth · the waveforms as band-limited wavetables.
    The same shapes as the UI's waveAt() (saw with an offset saw, pulse width, folding triangle, sine with feedback FM),
    taken apart into up to 1024 harmonics (the preview's PeriodicWave stops at 63, which made low notes dull), normalised
    like a PeriodicWave (peak 1), and stored as a mip-map: level L keeps 1024 >> L harmonics. Each level has 8-16 table
    points per period of its highest harmonic, so linear reading stays clean. SHAPE is stored in 5% steps; the voice
    blends the two nearest, so SHAPE moves smoothly.

    Choosing a level: level L is alias-free while f * harmonics(L) <= 0.45 sr. The voice plays the lowest such level and,
    in the first 15% of an octave past each switch point, blends in the level above (still under Nyquist there), so a
    glide or a vibrato never steps from bright to dull.                                                                */
#include <vector>
#include <array>
#include <atomic>

namespace obs
{
class Wavetables
{
public:
    static constexpr int LEVELS = 11, SHAPES = 21, WAVES = 4, H0 = 1024;   // waves: saw, pulse, triangle, sine (SUPER = 7 saws)
    struct Level { const float* t = nullptr; int n = 0; };                  // n points (+1 guard point = t[0])
    struct Table { Level level[LEVELS]; };

    /** builds the tables (once per process; ~50 ms). Call from the message thread (prepareToPlay / the constructor). */
    static void build();
    static bool isBuilt() noexcept { return ready.load(); }
    static const Table& get (int wave, int shapeIndex) noexcept;
    static constexpr int harmonics (int level) noexcept { return H0 >> level; }

    /** read at phase 0..1 (linear) */
    static inline float read (const Level& lv, double ph) noexcept
    {
        const double p = ph * lv.n; const int i = (int) p; const float fr = (float) (p - i);
        const float a = lv.t[i], b = lv.t[i + 1];
        return a + (b - a) * fr;
    }
    /** the level(s) for a fundamental of f Hz: a = the safe level, b = the brighter one to blend in by wb (0: none) */
    static void pick (double f, double sr, int& a, int& b, float& wb) noexcept;

    /** the naive shape (as in the UI): for the tests */
    static double waveAt (int w, double ph, double shape) noexcept;

private:
    static std::vector<float> data;
    static std::array<Table, WAVES * SHAPES> tables;
    static std::atomic<bool> ready;
};
} // namespace obs
