#include "Engine.h"

namespace cerb
{
using namespace dsp;

namespace
{
inline float dbg (float db)                    { return std::exp (db * 0.11512925f); }
} // namespace

// ------------------------------------------------------------------------- compressor
void BassComp::prepare (double s)
{
    const float sr = (float) s;
    rmsK = 1.f - std::exp (-1.f / (0.025f * sr));                      // long enough not to ripple on a low B
    pkA = std::exp (-1.f / (0.0005f * sr)); pkR = std::exp (-1.f / (0.060f * sr));
    att = std::exp (-1.f / (0.001f * sr));
    relFast = std::exp (-1.f / (0.070f * sr)); relSlow = std::exp (-1.f / (0.550f * sr));
    susK = 1.f - std::exp (-1.f / (0.800f * sr));
    fade.reset (s, 20.f, 1.f);
    reset();
}

float BassComp::curve (float lev, float thr, float ratio, float knee)
{
    const float over = lev - thr, slope = 1.f / ratio - 1.f;
    if (over <= -knee * 0.5f) return 0.f;
    if (over < knee * 0.5f) return slope * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.f * knee);
    return slope * over;
}

void BassComp::computeGain (const float* x, float* gain, int n, float a, bool on)
{
    fade.set (on ? 1.f : 0.f);
    a = clampf (a, 0.f, 1.f);
    const float thr = -10.f - 32.f * a, ratio = 1.f + 9.f * a, knee = 6.f;
    const float makeup = -0.9f * curve (-27.f, thr, ratio, knee);         // a typical bass low band reads about -27 dB here
    float most = 0.f;
    for (int i = 0; i < n; ++i)
    {
        const float v = x[i];
        ms += rmsK * (v * v - ms);
        const float av = std::abs (v);
        pk = av > pk ? pkA * (pk - av) + av : pkR * (pk - av) + av;
        // peak and RMS together: the peak part catches the pick attack, the RMS part sets the body
        const float levDb = 10.f * std::log10 (std::max (ms * 2.f, pk * pk * 0.5f) + 1.0e-12f);
        const float gr = curve (levDb, thr, ratio, knee);
        if (gr < grS) grS = att * (grS - gr) + gr;
        else
        {
            const float rel = relFast + (relSlow - relFast) * sustain;      // the longer it squeezes, the slower it lets go
            grS = rel * (grS - gr) + gr;
        }
        sustain += susK * (std::min (1.f, -grS / 6.f) - sustain);
        const float w = fade.next();
        gain[i] = 1.f + w * (dbg (grS + makeup) - 1.f);
        most = std::min (most, grS * w);
    }
    lastGr = -most;
}

// ------------------------------------------------------------------------- drive level calibration

float DriveCal::makeupDb (float gDb) const
{
    const float f = clampf (gDb / kStepDb, 0.f, (float) (kPoints - 1));
    const int i = std::min ((int) f, kPoints - 2);
    return db[(size_t) i] + (f - (float) i) * (db[(size_t) i + 1] - db[(size_t) i]);
}

namespace
{
/** Plays two plucked notes made of a band's harmonics (at a typical level for that band) through a drive
    circuit at every drive setting, and notes how much quieter or louder it comes out. */
template <class Circuit>
void measure (Circuit& c, double sr, double loHz, double hiHz, float rmsDb, DriveCal& cal)
{
    c.prepare (sr);
    const int n = (int) (sr * 0.3);
    std::vector<float> x ((size_t) n * 2, 0.f);
    for (int note = 0; note < 2; ++note)
    {
        const double f0 = note == 0 ? 55.0 : 41.2;
        for (int k = 1; k * f0 < hiHz; ++k)
        {
            if (k * f0 < loHz) continue;
            const double w = juce::MathConstants<double>::twoPi * k * f0 / sr, amp = 1.0 / k;
            for (int i = 0; i < n; ++i) x[(size_t) (note * n + i)] += (float) (amp * std::sin (w * i + 1.7 * k));
        }
        for (int i = 0; i < n; ++i) x[(size_t) (note * n + i)] *= std::exp (-(float) i / (float) (0.18 * sr));
    }
    double e = 0; for (float v : x) e += (double) v * v;
    const float norm = dbg (rmsDb) / (float) std::sqrt (e / (double) x.size());
    for (auto& v : x) v *= norm;
    const double inMs = (double) dbg (rmsDb) * dbg (rmsDb);
    for (int j = 0; j < DriveCal::kPoints; ++j)
    {
        const float gDb = DriveCal::kStepDb * (float) j, g1 = dbg (0.6f * gDb), g2 = dbg (0.4f * gDb);
        c.reset();
        double acc = 0;
        for (float v : x) { const float y = c.process (v, g1, g2); acc += (double) y * y; }
        cal.db[(size_t) j] = (float) (10.0 * std::log10 (inMs / std::max (acc / (double) x.size(), 1.0e-20)));
    }
}
}

void Engine::calibrate()
{
    // at the base rate (8x cheaper; the level it measures is the same): about 30 ms, once per prepare
    dsp::TubeDrive t; dsp::GrindDrive g;
    measure (t, sr, 200.0, 800.0, -30.f, calM);
    measure (g, sr, 800.0, 3200.0, -37.f, calH);
}

// ------------------------------------------------------------------------- engine
Engine::Engine()  = default;
Engine::~Engine() = default;

void Engine::prepare (double sampleRate, int maxBlockSize)
{
    sr = sampleRate;
    maxBlock = juce::jmax (32, maxBlockSize);
    for (auto* v : { &lowB, &midB, &highB, &dry, &lowGain }) v->assign ((size_t) maxBlock, 0.f);

    inG.reset (sr, 20.f, 1.f);  outG.reset (sr, 20.f, 1.f);
    gL.reset (sr, 20.f, 1.f);   gM.reset (sr, 20.f, 1.f);  gH.reset (sr, 20.f, 1.f);
    wM.reset (sr * 8, 15.f, 1.f); wH.reset (sr * 8, 15.f, 1.f);
    eqW.reset (sr, 15.f, 1.f);  cabW.reset (sr, 15.f, 1.f);
    xA.reset (sr, 30.f, 200.f, kSub, true);   xB.reset (sr, 30.f, 800.f, kSub, true);
    drvM.reset (sr, 25.f, 20.f, kSub, false); drvH.reset (sr, 25.f, 23.f, kSub, false);
    eHP.reset (sr, 30.f, 40.f, kSub, true);   eLP.reset (sr, 30.f, 8100.f, kSub, true);
    for (auto* g : { &g250, &g500, &g1k, &g1k5 }) g->reset (sr, 30.f, 0.f, kSub, false);

    gate.prepare (sr);
    comp.prepare (sr);

    using OS = juce::dsp::Oversampling<float>;
    osM = std::make_unique<OS> (1, 3, OS::filterHalfBandFIREquiripple, true, true);   // 8x
    osH = std::make_unique<OS> (1, 3, OS::filterHalfBandFIREquiripple, true, true);
    osM->initProcessing ((size_t) maxBlock);
    osH->initProcessing ((size_t) maxBlock);
    lat = (int) std::lround (osM->getLatencyInSamples());
    lowDelay.prepare (lat + 8);

    const double osr = sr * 8.0;
    tube.prepare (osr); grind.prepare (osr);
    calibrate();

    conv.reset();
    conv.prepare ({ sr, (juce::uint32) maxBlock, 1 });

    setCrossovers();
    setEq();
    reset();
}

void Engine::reset()
{
    gate.reset(); comp.reset();
    for (auto* b : { &aLP1, &aLP2, &aHP1, &aHP2, &bLP1, &bLP2, &bHP1, &bHP2, &cLP1, &cLP2, &cHP1, &cHP2,
                     &hp1, &hp2, &pk250, &pk500, &pk1k, &pk1k5, &lp1, &lp2 })
        b->reset();
    tube.reset(); grind.reset();
    if (osM) osM->reset();
    if (osH) osH->reset();
    lowDelay.clear();
    conv.reset();
}

void Engine::setImpulse (juce::AudioBuffer<float>&& ir, double irSr)
{
    conv.loadImpulseResponse (std::move (ir), irSr, juce::dsp::Convolution::Stereo::no,
                              juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
    impulseLoaded = true;
}

void Engine::setCrossovers()
{
    const float a = xA.value(), b = xB.value();
    constexpr float q = 0.70710678f;            // two Butterworth halves = Linkwitz-Riley 24 dB/oct
    aLP1.set (Biquad::LP, sr, a, q); aLP2.set (Biquad::LP, sr, a, q);
    aHP1.set (Biquad::HP, sr, a, q); aHP2.set (Biquad::HP, sr, a, q);
    bLP1.set (Biquad::LP, sr, b, q); bLP2.set (Biquad::LP, sr, b, q);
    bHP1.set (Biquad::HP, sr, b, q); bHP2.set (Biquad::HP, sr, b, q);
    cLP1.set (Biquad::LP, sr, b, q); cLP2.set (Biquad::LP, sr, b, q);   // the low band gets the same phase turn
    cHP1.set (Biquad::HP, sr, b, q); cHP2.set (Biquad::HP, sr, b, q);   // as mid+high get at b, so the bands sum flat
}

void Engine::setEq()
{
    constexpr float q = 0.70710678f;
    hp1.set (Biquad::HP, sr, eHP.value(), q); hp2.set (Biquad::HP, sr, eHP.value(), q);
    lp1.set (Biquad::LP, sr, eLP.value(), q); lp2.set (Biquad::LP, sr, eLP.value(), q);
    pk250.set (Biquad::Peak, sr, 250.f, 1.0f, g250.value());
    pk500.set (Biquad::Peak, sr, 500.f, 1.0f, g500.value());
    pk1k.set  (Biquad::Peak, sr, 1000.f, 1.0f, g1k.value());
    pk1k5.set (Biquad::Peak, sr, 1500.f, 1.2f, g1k5.value());
}

void Engine::process (float* x, int n, const Settings& s)
{
    Settings c = s;
    c.lX = clampf (c.lX, 60.f, 500.f);
    c.hX = clampf (c.hX, 300.f, 4000.f);
    if (c.hX < c.lX * 1.25f) c.hX = std::min (4000.f, c.lX * 1.25f);
    c.eHP = clampf (c.eHP, 10.f, 160.f);
    c.eLP = clampf (c.eLP, 3000.f, std::min (22000.f, (float) sr * 0.45f));
    for (int done = 0; done < n; )
    {
        const int m = std::min (maxBlock, n - done);
        chunk (x + done, m, c);
        done += m;
    }
}

void Engine::chunk (float* x, int n, Settings s)
{
    // ---- input
    inG.set (dbg (clampf (s.in, -24.f, 24.f)));
    float pk = 0.f;
    for (int i = 0; i < n; ++i) { x[i] *= inG.next(); pk = std::max (pk, std::abs (x[i])); }
    if (pk > inPeak.load (std::memory_order_relaxed)) inPeak.store (pk, std::memory_order_relaxed);

    // ---- gate
    gate.process (x, n, clampf (s.gate, -96.f, -20.f), s.gateOn);

    // ---- three bands
    xA.set (s.lX); xB.set (s.hX);
    for (int st = 0; st < n; st += kSub)
    {
        const int e = std::min (n, st + kSub);
        const bool a = xA.step(), b = xB.step();
        if (a || b) setCrossovers();
        for (int i = st; i < e; ++i)
        {
            const float v = x[i];
            float lo = aLP2.process (aLP1.process (v));
            const float rest = aHP2.process (aHP1.process (v));
            midB[(size_t) i]  = bLP2.process (bLP1.process (rest));
            highB[(size_t) i] = bHP2.process (bHP1.process (rest));
            lowB[(size_t) i]  = cLP2.process (cLP1.process (lo)) + cHP2.process (cHP1.process (lo));
        }
    }

    // ---- low: the compressor looks at the band now and squeezes it `lat` samples later
    //      (the delay that keeps it in time with the oversampled bands doubles as look-ahead)
    comp.computeGain (lowB.data(), lowGain.data(), n, s.lCmp * 0.01f, s.lowOn);
    grDb.store (comp.gainReductionDb(), std::memory_order_relaxed);
    for (int i = 0; i < n; ++i)
    {
        float v = lowB[(size_t) i];
        if (lat > 0) { lowDelay.push (v); v = lowDelay.at (lat); }
        lowB[(size_t) i] = v * lowGain[(size_t) i];
    }

    // ---- mid and high: the drives at 8x, then level-matched to the clean band
    auto drive = [n] (juce::dsp::Oversampling<float>& os, float* band, Glide& drv, float targetDb, float maxDb,
                      const DriveCal& cal, Smoother& wet, bool on, auto& circuit)
    {
        drv.set (targetDb);
        wet.set (on ? 1.f : 0.f);
        float* chans[1] = { band };
        juce::dsp::AudioBlock<float> blk (chans, 1, (size_t) n);
        auto up = os.processSamplesUp (blk);
        float* u = up.getChannelPointer (0);
        const int N = (int) up.getNumSamples();
        for (int st = 0; st < N; st += kSub * 8)
        {
            drv.step();
            const float gDb = drv.value(), g1 = dbg (0.6f * gDb), g2 = dbg (0.4f * gDb);
            const float lift = 2.f * (gDb / maxDb) * (gDb / maxDb);                  // a little louder at full drive, like a real one
            const float gc = dbg (cal.makeupDb (gDb) + lift);
            const int e = std::min (N, st + kSub * 8);
            for (int j = st; j < e; ++j)
            {
                const float d = u[j];
                const float y = circuit.process (d, g1, g2) * gc;       // back to (about) the clean band's loudness
                u[j] = d + wet.next() * (y - d);
            }
        }
        os.processSamplesDown (blk);
    };
    // knob -> gain: a little faster at the start, so the grit comes in across the whole turn, not just the top
    auto law = [] (float knob) { return std::pow (clampf (knob, 0.f, 100.f) * 0.01f, 0.7f); };
    drive (*osM, midB.data(),  drvM, law (s.mDrv) * kMidMaxDb,  kMidMaxDb,  calM, wM, s.midOn,  tube);
    drive (*osH, highB.data(), drvH, law (s.hDrv) * kHighMaxDb, kHighMaxDb, calH, wH, s.highOn, grind);

    // ---- sum at the band levels (-12 dB = unity; a switched-off band plays at unity)
    gL.set (s.lowOn  ? dbg (clampf (s.lLvl, -36.f, 6.f) + 12.f) : 1.f);
    gM.set (s.midOn  ? dbg (clampf (s.mLvl, -36.f, 6.f) + 12.f) : 1.f);
    gH.set (s.highOn ? dbg (clampf (s.hLvl, -36.f, 6.f) + 12.f) : 1.f);
    for (int i = 0; i < n; ++i)
        x[i] = lowB[(size_t) i] * gL.next() + midB[(size_t) i] * gM.next() + highB[(size_t) i] * gH.next();

    // ---- equalizer
    eHP.set (s.eHP); eLP.set (s.eLP);
    g250.set (clampf (s.e250, -12.f, 12.f)); g500.set (clampf (s.e500, -12.f, 12.f));
    g1k.set (clampf (s.e1k, -12.f, 12.f));   g1k5.set (clampf (s.e1k5, -12.f, 12.f));
    eqW.set (s.eqOn ? 1.f : 0.f);
    std::copy (x, x + n, dry.begin());
    for (int st = 0; st < n; st += kSub)
    {
        const int e = std::min (n, st + kSub);
        bool moved = false;
        for (auto* g : { &eHP, &eLP, &g250, &g500, &g1k, &g1k5 }) moved = g->step() || moved;
        if (moved) setEq();
        for (int i = st; i < e; ++i)
        {
            float v = hp2.process (hp1.process (x[i]));
            v = pk1k5.process (pk1k.process (pk500.process (pk250.process (v))));
            v = lp2.process (lp1.process (v));
            x[i] = dry[(size_t) i] + eqW.next() * (v - dry[(size_t) i]);
        }
    }

    // ---- cab (always running, so switching it on never plays a stale tail)
    cabW.set (s.cabOn && impulseLoaded.load (std::memory_order_relaxed) ? 1.f : 0.f);
    std::copy (x, x + n, dry.begin());
    {
        float* chans[1] = { x };
        juce::dsp::AudioBlock<float> blk (chans, 1, (size_t) n);
        juce::dsp::ProcessContextReplacing<float> ctx (blk);
        conv.process (ctx);
    }
    for (int i = 0; i < n; ++i) x[i] = dry[(size_t) i] + cabW.next() * (x[i] - dry[(size_t) i]);

    // ---- output
    outG.set (dbg (clampf (s.out, -24.f, 24.f)));
    float op = 0.f; bool bad = false;
    for (int i = 0; i < n; ++i)
    {
        x[i] *= outG.next();
        if (! std::isfinite (x[i])) { bad = true; x[i] = 0.f; }
        op = std::max (op, std::abs (x[i]));
    }
    if (bad) reset();                         // never let one bad sample poison the filters
    if (op > outPeak.load (std::memory_order_relaxed)) outPeak.store (op, std::memory_order_relaxed);
    tap.push (x, n);
}
} // namespace cerb
