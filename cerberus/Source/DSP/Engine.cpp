#include "Engine.h"

namespace cerb
{
using namespace dsp;

namespace
{
constexpr float kBias = 0.22f;                 // mid drive: asymmetry (even harmonics, tube-like)
inline float shapeHigh (float u)               // high drive: cubic clipper, flat-topped above 1.5
{
    u = clampf (u, -1.5f, 1.5f);
    return u - u * u * u * (1.f / 6.75f);
}
inline float dbg (float db)                    { return std::exp (db * 0.11512925f); }
} // namespace

// ------------------------------------------------------------------------- compressor
void BassComp::prepare (double s)
{
    det = 1.f - std::exp (-1.f / (0.020f * (float) s));
    att = std::exp (-1.f / (0.010f * (float) s));
    rel = std::exp (-1.f / (0.150f * (float) s));
    fade.reset (s, 20.f, 1.f);
    reset();
}

void BassComp::process (float* x, int n, float a, bool on)
{
    fade.set (on ? 1.f : 0.f);
    a = clampf (a, 0.f, 1.f);
    const float thr = -12.f - 30.f * a, ratio = 1.f + 7.f * a, knee = 8.f, slope = 1.f / ratio - 1.f, makeup = 6.f * a;
    float most = 0.f;
    for (int i = 0; i < n; ++i)
    {
        ms += det * (x[i] * x[i] - ms);
        const float lev = 10.f * std::log10 (ms + 1.0e-12f) + 3.f;      // RMS -> roughly peak
        const float over = lev - thr;
        float gr = 0.f;
        if (over > -knee * 0.5f)
            gr = over < knee * 0.5f ? slope * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.f * knee) : slope * over;
        grS = gr < grS ? att * (grS - gr) + gr : rel * (grS - gr) + gr;
        const float w = fade.next();
        x[i] *= 1.f + w * (dbg (grS + makeup) - 1.f);
        most = std::min (most, grS * w);
    }
    lastGr = -most;
}

// ------------------------------------------------------------------------- engine
Engine::Engine()  = default;
Engine::~Engine() = default;

void Engine::prepare (double sampleRate, int maxBlockSize)
{
    sr = sampleRate;
    maxBlock = juce::jmax (32, maxBlockSize);
    for (auto* v : { &lowB, &midB, &highB, &dry }) v->assign ((size_t) maxBlock, 0.f);

    inG.reset (sr, 20.f, 1.f);  outG.reset (sr, 20.f, 1.f);
    gL.reset (sr, 20.f, 1.f);   gM.reset (sr, 20.f, 1.f);  gH.reset (sr, 20.f, 1.f);
    wM.reset (sr * 4, 15.f, 1.f); wH.reset (sr * 4, 15.f, 1.f);
    eqW.reset (sr, 15.f, 1.f);  cabW.reset (sr, 15.f, 1.f);
    xA.reset (sr, 30.f, 200.f, kSub, true);   xB.reset (sr, 30.f, 800.f, kSub, true);
    drvM.reset (sr, 25.f, 18.f, kSub, false); drvH.reset (sr, 25.f, 21.f, kSub, false);
    eHP.reset (sr, 30.f, 40.f, kSub, true);   eLP.reset (sr, 30.f, 8100.f, kSub, true);
    for (auto* g : { &g250, &g500, &g1k, &g1k5 }) g->reset (sr, 30.f, 0.f, kSub, false);

    gate.prepare (sr);
    comp.prepare (sr);

    using OS = juce::dsp::Oversampling<float>;
    osM = std::make_unique<OS> (1, 2, OS::filterHalfBandFIREquiripple, true, true);
    osH = std::make_unique<OS> (1, 2, OS::filterHalfBandFIREquiripple, true, true);
    osM->initProcessing ((size_t) maxBlock);
    osH->initProcessing ((size_t) maxBlock);
    lat = (int) std::lround (osM->getLatencyInSamples());
    lowDelay.prepare (lat + 8);

    const double osr = sr * 4.0;
    dcM.prepare (osr); dcH.prepare (osr);
    postM.set (Biquad::LP, osr, 5500.f, 0.707f);
    postH.set (Biquad::LP, osr, 7500.f, 0.707f);
    tanhBias = fastTanh (kBias);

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
                     &hp1, &hp2, &pk250, &pk500, &pk1k, &pk1k5, &lp1, &lp2, &postM, &postH })
        b->reset();
    dcM.reset(); dcH.reset();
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

    // ---- low: compressor, kept in time with the oversampled bands
    comp.process (lowB.data(), n, s.lCmp * 0.01f, s.lowOn);
    grDb.store (comp.gainReductionDb(), std::memory_order_relaxed);
    if (lat > 0)
        for (int i = 0; i < n; ++i) { lowDelay.push (lowB[(size_t) i]); lowB[(size_t) i] = lowDelay.at (lat); }

    // ---- mid and high: drive at 4x
    auto drive = [n] (juce::dsp::Oversampling<float>& os, float* band, Glide& drv, float targetDb, Smoother& wet,
                      bool on, DcBlocker& dc, Biquad& post, bool mid, float tb, float postScale)
    {
        drv.set (targetDb);
        wet.set (on ? 1.f : 0.f);
        float* chans[1] = { band };
        juce::dsp::AudioBlock<float> blk (chans, 1, (size_t) n);
        auto up = os.processSamplesUp (blk);
        float* u = up.getChannelPointer (0);
        const int N = (int) up.getNumSamples();
        for (int st = 0; st < N; st += kSub * 4)
        {
            drv.step();
            const float gDb = drv.value(), gin = dbg (gDb), gout = dbg (-postScale * gDb);
            const int e = std::min (N, st + kSub * 4);
            for (int j = st; j < e; ++j)
            {
                const float d = u[j];
                float y = mid ? fastTanh (d * gin + kBias) - tb : shapeHigh (d * gin);
                y = post.process (dc.process (y)) * gout;
                u[j] = d + wet.next() * (y - d);
            }
        }
        os.processSamplesDown (blk);
    };
    drive (*osM, midB.data(),  drvM, clampf (s.mDrv, 0.f, 100.f) * 0.40f, wM, s.midOn,  dcM, postM, true,  tanhBias, 0.85f);
    drive (*osH, highB.data(), drvH, clampf (s.hDrv, 0.f, 100.f) * 0.46f, wH, s.highOn, dcH, postH, false, 0.f,      0.85f);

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
