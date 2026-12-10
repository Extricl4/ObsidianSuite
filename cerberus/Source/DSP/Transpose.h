#pragma once
// ============================================================================
//  CERBERUS · TRANSPOSE: a pitch shifter made for bass
//  ----------------------------------------------------------------------------
//  Spectral shifters (phase vocoders) need ~200 ms windows to resolve an E1
//  cleanly, which is unplayable live and smears fast palm-muted notes together.
//  This one works in the time domain, which suits a (mostly) one-note-at-a-time
//  bass:
//
//    * the input is read back at the new speed (2^(semitones/12)) through a
//      16-tap windowed-sinc interpolator: exact pitch, nothing in between;
//    * the read position drifts away from the input; when it has drifted a
//      little more than one cycle of the note, it jumps by a whole number of
//      cycles, found by cross-correlating the waveform (so the splice lands on
//      the same point of the wave) and blended over 6 ms;
//    * every pick attack is found on the way in, and the read position is moved
//      (just before the attack, in the end of the previous note) so the attack
//      comes out exactly `latency()` samples late. Note timing stays exact and
//      attacks stay punchy; only the sustains between them float a little.
//
//  Latency: ~12 ms transposing down, ~15-43 ms up (more the further up; reported to the DAW). Going up,
//  the input is low-passed below the new Nyquist first, so nothing folds back.
//  No allocation, locks or system calls in process().
// ============================================================================
#include <vector>
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <array>

namespace cerb::dsp
{

class BassTranspose
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        // ring: 0.5 s is plenty (largest delay ~0.1 s)
        int size = 1; while (size < (int) (sr * 0.5)) size <<= 1;
        ring.assign ((size_t) size, 0.f); mask = size - 1;
        fadeLen = std::max (16, (int) std::lround (0.006 * sr));
        fade.resize ((size_t) fadeLen);
        for (int i = 0; i < fadeLen; ++i)
            fade[(size_t) i] = 0.5f - 0.5f * std::cos (3.14159265f * (float) (i + 1) / (float) (fadeLen + 1));
        jMin = std::max (8, (int) std::lround (0.0022 * sr));        // shortest jump (a 450 Hz cycle)
        jMax = (int) std::lround (0.042 * sr);                       // longest (a 24 Hz cycle)
        matchLen = (int) std::lround (0.030 * sr);                   // how much waveform a splice is matched on (a B0 cycle)
        buildSinc();
        // onset detector
        hopLen = std::max (8, (int) std::lround (0.001 * sr));
        det1.setHP (sr, 1500.0, 0.5412); det2.setHP (sr, 1500.0, 1.3066);
        refractory = (int) (0.045 * sr);
        setSemitones (0.f);
        reset();
    }

    void reset()
    {
        std::fill (ring.begin(), ring.end(), 0.f);
        w = 0; posA = posB = -(double) latencyFor (ratio); fading = false; fadePos = 0;
        det1.reset(); det2.reset(); hops.fill (0.f); hfRing.fill (0.f); hopAcc = 0; hopPos = 0; hopHead = 0;
        sinceOnset = 1000; nextTry = 0; lastAttack = 0;
        onsetCount = 0; onsetHead = 0;
        aa1.reset(); aa2.reset();
    }

    /** -12..+12 semitones (0 = straight through, but the caller bypasses this then). */
    void setSemitones (float st)
    {
        const double r = std::pow (2.0, (double) st / 12.0);
        if (r == ratio) return;
        const bool flip = latencyFor (r) != latencyFor (ratio);
        ratio = r;
        // keep the input below the new Nyquist when reading it faster
        const double fc = std::min (0.45 * sr / std::max (1.0, ratio), 0.47 * sr);
        aa1.setLP (sr, fc, 0.5412); aa2.setLP (sr, fc, 1.3066);      // 4th-order Butterworth
        aaOn = ratio > 1.0001;
        if (flip) { posA = (double) w - latencyFor (ratio); fading = false; lastAttack = w; }
    }

    int attacksSeen() const { return attacks; }       // (for tests)
    std::vector<int64_t> debugSeen, debugAligned;     // (for tests: where attacks were found / lined up)
    std::vector<float> debugSplice;                   // (for tests: jump, match of each cycle splice)
    /** Samples late the pick attacks come out (fixed going down; going up it grows with the shift). */
    int latency() const { return latencyFor (ratio); }
    int latencyForSemitones (float st) const { return latencyFor (std::pow (2.0, (double) st / 12.0)); }

    /** While TRANSPOSE is off: keep listening (so switching on starts from real signal, not silence). */
    void feed (const float* in, int n)
    {
        for (int i = 0; i < n; ++i) { ring[(size_t) (w & mask)] = in[i]; ++w; }
    }
    /** Switching on (or between up and down): read from `latency()` back, forget pending attacks. */
    void restart()
    {
        posA = posB = (double) w - latency(); fading = false; fadePos = 0;
        onsetCount = 0; onsetHead = 0; nextTry = 0; lastAttack = w; sinceOnset = 1000;
        aa1.reset(); aa2.reset();
    }

    void process (const float* in, float* out, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            float x = in[i];
            if (aaOn) x = aa2.process (aa1.process (x));
            ring[(size_t) (w & mask)] = x;
            detectOnset (x);
            ++w;
            out[i] = next();
        }
    }

private:
    // ---------------------------------------------------------------- reading
    float read (double pos) const
    {
        const double fl = std::floor (pos);
        const int64_t i = (int64_t) fl;
        const double frac = pos - fl;
        const int ph = (int) (frac * kPhases);
        const float t = (float) (frac * kPhases - ph);
        const float* c0 = &sinc[(size_t) ph * kTaps];
        const float* c1 = &sinc[(size_t) (ph + 1) * kTaps];
        float acc = 0.f;
        for (int k = 0; k < kTaps; ++k)
        {
            const float c = c0[k] + t * (c1[k] - c0[k]);
            acc += c * ring[(size_t) ((i - kTaps / 2 + 1 + k) & mask)];
        }
        return acc;
    }

    float next()
    {
        const double now = (double) w;                      // the sample just written is w - 1
        float y;
        if (! fading) y = read (posA);
        else
        {
            const float g = fade[(size_t) fadePos];
            y = (1.f - g) * read (posA) + g * read (posB);
            posB += ratio;
            if (++fadePos >= fadeLen) { posA = posB; fading = false; }
        }
        posA += ratio;
        if (! fading) steer (now);
        return y;
    }

    // ---------------------------------------------------------------- steering
    int latencyFor (double r) const
    {
        // down: the attack alignment needs one fade plus the detector's reaction (~5 ms);
        // up: the read position runs ahead during a fade, so it needs a little more room
        const double fadeS = 0.006;
        if (r <= 1.0) return (int) std::lround ((fadeS + 0.0055) * sr);
        // up: the read position catches up (r - 1) samples per sample; after an attack it needs ~1 low
        // cycle of room before it must jump back, so the attack isn't played twice
        return (int) std::lround (((2.0 * r - 1.0) * fadeS + 0.0015 + 0.024 * std::min (1.0, (r - 1.0) * 4.0)) * sr);
    }
    double minDelay() const
    {
        const double head = kTaps / 2 + 2;                 // the interpolator looks this far ahead
        return ratio <= 1.0 ? fadeLen * ratio + head
                            : (2.0 * ratio - 1.0) * fadeLen + head;
    }

    void steer (double now)
    {
        const double d = now - posA;                        // current delay
        if (d < kTaps / 2 + 1)                              // (can't happen; if it ever did: jump back a safe way)
        {
            posA = now - latency(); return;
        }
        const int L = latency();
        // 1) a pick attack is coming: arrive at it exactly L samples after it went in
        while (onsetCount > 0)
        {
            const int64_t o = onsets[(size_t) onsetHead];
            if ((double) o <= posA + ratio) { lastAttack = o; pop(); continue; }   // already passed (too close to align)
            const double nStar = (double) (o + L);                         // the output sample the attack should be
            // act when the fade must start to end just before the attack, or earlier if the read position
            // is about to reach the attack too soon (it runs ahead going up, or after a cycle splice)
            const double reachIn = ((double) o - posA) / ratio;
            if (now < nStar - fadeLen - 1 && reachIn > fadeLen + 2) break;  // not yet
            const double target = (double) o - ratio * (nStar - now);      // B starts at output sample `now`
            pop();
            if (std::abs (target - posA) > 0.5 && now - target >= minDelay() * 0.5)
            {
                if (debugAligned.size() < debugAligned.capacity()) debugAligned.push_back (o);
                startFade (target);
                nextTry = (int64_t) (nStar + 0.03 * sr);       // let the attack ring before any cycle splice
                lastAttack = o;
                return;
            }
        }
        // 2) keep the delay in range with splices on whole cycles
        if (now < (double) nextTry) return;
        const double dMin = minDelay();
        if (ratio < 1.0)
        {
            double room = d - dMin;                                        // how far forward we may jump
            if (onsetCount > 0)                                            // ...but not onto/over a coming attack
                room = std::min (room, (double) onsets[(size_t) onsetHead] - posA - ratio * fadeLen - 2.0 * hopLen);
            if (room < jMin) return;
            const int hi = (int) std::min ((double) jMax, room);
            const bool forced = d > dMin + jMax + fadeLen;
            double j; float c; bool inside;
            bestJump (posA, jMin, hi, +1, j, c, inside);
            // a real match: high, and a true peak (not just the end of the range still growing toward it)
            if ((c > 0.95f && inside) || forced || (hi >= jMax && c > 0.6f))
            {
                if (debugSplice.size() + 2 <= debugSplice.capacity()) { debugSplice.push_back ((float) j); debugSplice.push_back (c); }
                startFade (posA + j);
            }
            else nextTry = (int64_t) now + (int) (0.002 * sr);
        }
        else if (ratio > 1.0)
        {
            if (d > dMin + 1) return;
            // the jump back must at least cover what the fade itself eats (the read position keeps gaining
            // (r - 1) a sample during it), or the delay would shrink splice after splice
            const int lo = std::max (jMin, (int) std::ceil ((ratio - 1.0) * fadeLen + (dMin - d) + 2.0));
            double room = std::min ((double) (ring.size() / 2) - d, posA - (double) lastAttack - fadeLen);   // (not back across the last attack)
            if (room < lo) room = std::min ((double) jMax, (double) (ring.size() / 2) - d);                  // (no choice left)
            const int hi = std::max (lo, (int) std::min ((double) jMax, room));
            double j; float c; bool inside;
            bestJump (posA, lo, hi, -1, j, c, inside);
            startFade (posA - j);
        }
    }

    void startFade (double target) { posB = target; fading = true; fadePos = 0; }

    /** Best whole-cycle jump from `pos` (dir +1 forward, -1 back) in [lo, hi] samples. It compares the
        30 ms of waveform just played with the 30 ms before the landing point (normalised correlation):
        a full cycle of the lowest notes, so a fraction of a cycle can't pass for a match. Coarse (every
        4th lag and sample), then fine, then the peak to a fraction of a sample. */
    void bestJump (double pos, int lo, int hi, int dir, double& bestJ, float& bestC, bool& interior) const
    {
        const int64_t a = (int64_t) std::floor (pos);
        const int win = matchLen;
        auto score = [&] (int j, int step)
        {
            double xy = 0, xx = 0, yy = 0;
            const int64_t b = a + dir * (int64_t) j;
            for (int k = -win; k < 0; k += step)
            {
                const float x = ring[(size_t) ((a + k) & mask)], y = ring[(size_t) ((b + k) & mask)];
                xy += (double) x * y; xx += (double) x * x; yy += (double) y * y;
            }
            return (float) (xy / std::sqrt (xx * yy + 1.0e-20));
        };
        // when two matches are about as good, take the one that keeps the delay lowest
        auto pref = [&] (int j) { const float t = (float) (j - lo) / (float) std::max (1, hi - lo); return dir > 0 ? 0.02f * t : -0.02f * t; };
        int coarse = lo; float coarseS = -2.f;
        for (int j = lo; j <= hi; j += 4)
        {
            const float sc = score (j, 4) + pref (j);
            if (sc > coarseS) { coarseS = sc; coarse = j; }
        }
        int bj = coarse; float bestS = -3.f; bestC = -2.f;
        for (int j = std::max (lo, coarse - 4); j <= std::min (hi, coarse + 4); ++j)
        {
            const float c = score (j, 1);
            if (c + pref (j) > bestS) { bestS = c + pref (j); bestC = c; bj = j; }
        }
        // the true peak, to a fraction of a sample (a cycle is rarely a whole number of samples)
        interior = bj > lo && bj < hi;
        bestJ = bj;
        if (interior)
        {
            const float cm = score (bj - 1, 1), cp = score (bj + 1, 1), den = cm - 2.f * bestC + cp;
            if (den < -1.0e-6f) bestJ = bj + std::clamp (0.5 * (double) (cm - cp) / den, -0.5, 0.5);
        }
    }

    // ---------------------------------------------------------------- pick attacks
    void detectOnset (float x)
    {
        // the pick's click: energy above ~1.5 kHz (4th-order high-pass, so the note's own low waveform
        // can't trigger it), in 1 ms hops. An attack = the last 2 ms beating the loudest 2 ms of the
        // 40 ms before by 6 dB (against the loudest, not the average: a bright note's every cycle has a
        // little click of its own, and those must not count)
        const float h = det2.process (det1.process (x));
        hfRing[(size_t) (w & (kHfRing - 1))] = h;
        hopAcc += h * h;
        if (++hopPos < hopLen) return;
        hopPos = 0;
        const float now2 = hopAcc + hops[(size_t) ((hopHead + kHops - 1) % kHops)];
        float before = 0.f;
        for (int k = 2; k < kHops; ++k)
        {
            const int i = (hopHead + kHops - k) % kHops, i2 = (i + kHops - 1) % kHops;
            before = std::max (before, hops[(size_t) i] + hops[(size_t) i2]);
        }
        hops[(size_t) hopHead] = hopAcc; hopHead = (hopHead + 1) % kHops; hopAcc = 0.f;
        if (++sinceOnset * hopLen > refractory && now2 > 1.0e-7f * hopLen && now2 > 4.0f * before)
        {
            // where in those 2 ms it starts: the first sample above a quarter of their peak
            float pk = 0.f;
            for (int k = 0; k < 2 * hopLen; ++k) pk = std::max (pk, std::abs (hfRing[(size_t) ((w - k) & (kHfRing - 1))]));
            int64_t at = w - 2 * hopLen;
            for (int k = 2 * hopLen - 1; k >= 0; --k)
                if (std::abs (hfRing[(size_t) ((w - k) & (kHfRing - 1))]) > 0.25f * pk) { at = w - k; break; }
            sinceOnset = 0; ++attacks;
            push (at);
            if (debugSeen.size() < debugSeen.capacity()) debugSeen.push_back (at);
        }
    }
    void push (int64_t o)
    {
        if (onsetCount == (int) onsets.size()) pop();
        onsets[(size_t) ((onsetHead + onsetCount) % (int) onsets.size())] = o; ++onsetCount;
    }
    void pop() { onsetHead = (onsetHead + 1) % (int) onsets.size(); --onsetCount; }
    float coef (double s) const { return (float) (1.0 - std::exp (-1.0 / (s * sr))); }

    // ---------------------------------------------------------------- interpolator
    static constexpr int kTaps = 16, kPhases = 256;
    void buildSinc()
    {
        sinc.assign ((size_t) (kPhases + 1) * kTaps, 0.f);
        const double pi = 3.14159265358979, beta = 7.0, fc = 0.94;      // cut-off re Nyquist
        auto i0 = [] (double v) { double s = 1, t = 1; for (int k = 1; k < 30; ++k) { t *= (v / (2 * k)) * (v / (2 * k)); s += t; } return s; };
        for (int p = 0; p <= kPhases; ++p)
        {
            const double frac = (double) p / kPhases;
            double sum = 0;
            for (int k = 0; k < kTaps; ++k)
            {
                const double t = (double) (k - kTaps / 2 + 1) - frac;            // tap position re the read point
                const double u = t / (kTaps / 2.0);
                const double win = std::abs (u) >= 1.0 ? 0.0 : i0 (beta * std::sqrt (1.0 - u * u)) / i0 (beta);
                const double s = std::abs (t) < 1e-9 ? fc : std::sin (pi * fc * t) / (pi * t);
                sinc[(size_t) p * kTaps + k] = (float) (s * win);
                sum += s * win;
            }
            for (int k = 0; k < kTaps; ++k) sinc[(size_t) p * kTaps + k] = (float) (sinc[(size_t) p * kTaps + k] / sum);
        }
    }

    struct LP2
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void setLP (double fs, double f, double q)
        {
            const double wv = 2.0 * 3.14159265358979 * f / fs, cw = std::cos (wv), sw = std::sin (wv), al = sw / (2 * q), a0 = 1 + al;
            const double s2 = std::sin (0.5 * wv), omc = 2 * s2 * s2;
            b0 = omc * 0.5 / a0; b1 = omc / a0; b2 = b0; a1 = -2 * cw / a0; a2 = (1 - al) / a0;
        }
        void setHP (double fs, double f, double q)
        {
            const double wv = 2.0 * 3.14159265358979 * f / fs, cw = std::cos (wv), sw = std::sin (wv), al = sw / (2 * q), a0 = 1 + al;
            b0 = (1 + cw) * 0.5 / a0; b1 = -(1 + cw) / a0; b2 = b0; a1 = -2 * cw / a0; a2 = (1 - al) / a0;
        }
        void reset() { z1 = z2 = 0; }
        float process (float xf) { const double x = xf, y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return (float) y; }
    };

    double sr = 48000.0, ratio = 1.0;
    std::vector<float> ring, fade, sinc;
    int mask = 0, fadeLen = 288, fadePos = 0, jMin = 100, jMax = 2000, matchLen = 960;
    int64_t w = 0, nextTry = 0, lastAttack = 0;
    double posA = 0, posB = 0;
    bool fading = false, aaOn = false;
    LP2 aa1, aa2, det1, det2;
    // onset detector
    static constexpr int kHops = 40, kHfRing = 512;
    std::array<float, kHops> hops {}; std::array<float, kHfRing> hfRing {};
    float hopAcc = 0; int hopPos = 0, hopHead = 0, hopLen = 48;
    int sinceOnset = 0, refractory = 2000, attacks = 0;
    std::vector<int64_t> onsets = std::vector<int64_t> (16, 0);
    int onsetCount = 0, onsetHead = 0;
};

} // namespace cerb::dsp
