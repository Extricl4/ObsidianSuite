#include "Engine.h"
#include "ObsidianData.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace obsamp
{
using namespace obs::dsp;

// ----------------------------------------------------------------------------- the captures
const CaptureInfo& captureInfo (int i)
{
    static const CaptureInfo info[kCaptures] = {
        { "Head - tonecast.nam",                              "tonecast",  false },   // 0
        { "Head with Blower Box - tonecast.nam",              "tonecast",  false },   // 1
        { "Head with Plumes M2 - tonecast.nam",               "tonecast",  false },   // 2
        { "EL34 - devyriffs.nam",                             "devyriffs", false },   // 3
        { "6L6-EL34 combo - matty.nam",                       "matty",     false },   // 4
        { "KT66 412 rig - tonecast.nam",                      "tonecast",  true  },   // 5
        { "KT66 412 rig with Nephilim Tight - tonecast.nam",  "tonecast",  true  },   // 6
        { "KT66 412 rig with Nephilim Beefy - tonecast.nam",  "tonecast",  true  },   // 7
        { "Rig - hiagogtr.nam",                               "hiagogtr",  true  },   // 8
    };
    return info[juce::jlimit (0, kCaptures - 1, i)];
}

/*  The switches:
      CAPTURE  I  tonecast head      LOW: the head    HIGH: + Blower Box (UPPER) / + Plumes M2 (LOWER), real captures
               II devyriffs EL34     LOW: the amp     HIGH: + modelled boost (fitted to the Blower Box / Plumes captures)
               III matty 6L6/EL34    LOW: the amp     HIGH: + modelled boost (same)
               IV tonecast KT66 rig  LOW: the rig     HIGH: + Nephilim Tight (UPPER) / Beefy (LOWER), real captures
               V  hiagogtr rig       LOW: the rig     HIGH: + modelled boost (fitted to the Nephilim captures)
      VOICE on LOW: UPPER = as captured, LOWER = fuller low mids, softer top (after the amp).                       */
Route route (int capture, int highlow, int voice)
{
    capture = juce::jlimit (0, 4, capture); highlow = highlow ? 1 : 0; voice = voice ? 1 : 0;
    Route r;
    r.setting = capture * 4 + highlow * 2 + voice;
    static const int lowCap[5] = { 0, 3, 4, 5, 8 };
    if (highlow == 1) { r.cap = lowCap[capture]; r.lowVoice = voice == 1; return r; }
    switch (capture)
    {
        case 0:  r.cap = voice ? 2 : 1; break;
        case 3:  r.cap = voice ? 7 : 6; break;
        case 4:  r.cap = 8; r.boost = 2 + voice; break;
        default: r.cap = lowCap[capture]; r.boost = voice; break;
    }
    return r;
}

/*  The modelled boosts, fitted with tools/fit_boost.py: gain + high-pass + one peak in front of the plain capture,
    chosen so the result matches the real boosted capture (third-octave spectrum and how squashed it is).          */
struct BoostSpec { float gainDb, hpHz, peakHz, peakDb; };
static constexpr BoostSpec kBoostSpec[kBoosts] = {
    { 7.0f, 245.f, 2200.f, 2.6f },     // amp, UPPER  (Blower Box)
    { 4.1f, 181.f, 1296.f, 0.0f },     // amp, LOWER  (Plumes M2)
    { 8.5f,  74.f, 1904.f, 3.6f },     // rig, UPPER  (Nephilim Tight)
    { 5.7f, 141.f,  713.f, 3.7f },     // rig, LOWER  (Nephilim Beefy)
};

/*  Level match, dB per setting (capture*4 + highlow*2 + voice), measured by ObsidianTest --measure: with all knobs
    at 5, every setting plays the test riff at -18 dB loudness (K-weighted, like a LUFS meter).                     */
/*  CAB off: the raw amp, trimmed to play as loud as it does through the cab (measured by ObsidianTest --measure).   */
const float Engine::kRawTrimDb = 5.56f;

const float Engine::kMatchDb[kSettings] = {
    -5.30f, -5.03f, -5.03f, -4.43f,     // I    HIGH UPPER, HIGH LOWER, LOW UPPER, LOW LOWER
    -4.83f, -4.61f, -4.71f, -3.94f,     // II
    -4.73f, -3.81f, -3.76f, -3.58f,     // III
     1.65f,  2.69f,  1.88f,  2.49f,     // IV
     0.19f,  0.96f,  0.18f,  0.73f };   // V

void Engine::Boost::set (double rate, int which)
{
    const auto& b = kBoostSpec[which];
    hp.set (Biquad::HP, rate, b.hpHz, 0.7f);
    peak.set (Biquad::Peak, rate, b.peakHz, 0.9f, b.peakDb);
    gain = dbToGain (b.gainDb);
}
void Engine::Boost::process (const float* in, float* out, int n)
{
    for (int i = 0; i < n; ++i) out[i] = peak.process (hp.process (in[i])) * gain;
}

// ----------------------------------------------------------------------------- set-up
Engine::Engine() = default;
Engine::~Engine() = default;

int Engine::loadedCaptures() const
{
    int k = 0; for (auto& c : caps) k += c != nullptr; return k;
}

static const char* resourceFor (const char* originalName, int& size)
{
    for (int i = 0; i < ObsidianData::namedResourceListSize; ++i)
        if (juce::String (ObsidianData::originalFilenames[i]) == originalName)
            return ObsidianData::getNamedResource (ObsidianData::namedResourceList[i], size);
    size = 0; return nullptr;
}

juce::String Engine::prepare (double rate, int block)
{
    sr = rate > 0 ? rate : 48000.0;
    maxBlock = juce::jmax (32, block);
    rampLen = juce::jmax (64, (int) (sr * 0.04));

    // the captures: the first time from the plugin's own data, later just re-prepared for the new rate
    juce::StringArray errors;
    if (caps.empty())
    {
        caps.resize ((size_t) kCaptures);
        for (int i = 0; i < kCaptures; ++i)
        {
            int size = 0;
            const char* data = resourceFor (captureInfo (i).file, size);
            juce::String err;
            if (data != nullptr && size > 0)
                caps[(size_t) i] = NamEngine::loadText (std::string (data, (size_t) size), juce::String (captureInfo (i).file).upToLastOccurrenceOf (".", false, false), sr, maxBlock, err);
            else err = "missing from the plugin";
            if (caps[(size_t) i] == nullptr) errors.add (juce::String (captureInfo (i).file) + ": " + err);
        }
    }
    else
        for (auto& c : caps) if (c != nullptr && ! c->prepare (sr, maxBlock)) errors.add (c->name() + ": could not prepare");
    loadError = errors.joinIntoString ("\n");

    lat = 0;
    for (auto& c : caps) if (c != nullptr) lat = juce::jmax (lat, c->latencySamples());

    // the cab (Mesa 4x12, SM57) for the amp-only captures. Resampled here, scaled so it plays exactly as loud at every
    // sample rate, and handed over already at the host's rate (JUCE then neither resamples nor normalises it)
    if (cabIr.empty() && ! cabMissing)
    {
        int size = 0;
        const char* ir = resourceFor ("cab_4x12.wav", size);
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> rd (ir != nullptr ? wav.createReaderFor (new juce::MemoryInputStream (ir, (size_t) size, false), true) : nullptr);
        if (rd != nullptr && rd->lengthInSamples > 8)
        {
            juce::AudioBuffer<float> b (1, (int) rd->lengthInSamples);
            rd->read (&b, 0, b.getNumSamples(), 0, true, false);
            cabIr.assign (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
            cabIrRate = rd->sampleRate;
            double e = 0; for (float v : cabIr) e += (double) v * v;                     // unit energy at its own rate
            const float g = e > 0 ? (float) (1.0 / std::sqrt (e)) : 1.f;
            const int fade = juce::jmin ((int) cabIr.size() / 4, (int) (cabIrRate * 0.005));
            for (size_t i = 0; i < cabIr.size(); ++i)
            {
                const int left = (int) (cabIr.size() - 1 - i);
                cabIr[i] *= g * (left < fade ? (float) left / (float) fade : 1.f);
            }
        }
        else { cabMissing = true; loadError << (loadError.isEmpty() ? "" : "\n") << "cab IR missing from the plugin"; }
    }
    cabConv.prepare ({ sr, (juce::uint32) maxBlock, 1 });
    if (! cabIr.empty())
    {
        const double ratio = cabIrRate / sr;                                           // IR samples per output sample
        const int len = juce::jmax (8, (int) std::floor ((double) cabIr.size() / ratio));
        juce::AudioBuffer<float> b (1, len);
        if (std::abs (ratio - 1.0) < 1.0e-9) std::copy (cabIr.begin(), cabIr.begin() + len, b.getWritePointer (0));
        else
        {
            juce::LagrangeInterpolator li;
            li.process (ratio, cabIr.data(), b.getWritePointer (0), len, (int) cabIr.size(), 0);
            b.applyGain ((float) ratio);                                               // keeps the cab's loudness the same
        }
        cabConv.loadImpulseResponse (std::move (b), sr, juce::dsp::Convolution::Stereo::no, juce::dsp::Convolution::Trim::no,
                                     juce::dsp::Convolution::Normalise::no);
    }

    for (auto* v : { &xd, &vin, &vout, &preCab, &noCab, &wet, &dry }) v->assign ((size_t) maxBlock, 0.f);
    for (auto& b : bbuf) b.assign ((size_t) maxBlock, 0.f);
    for (int i = 0; i < kBoosts; ++i) boosts[(size_t) i].set (sr, i);
    dryLine.assign ((size_t) lat + 1, 0.f); dryPos = 0;
    dc.prepare (sr);
    resetState();
    return loadError;
}

void Engine::reset()
{
    for (auto& c : caps) if (c != nullptr) c->prepare (sr, maxBlock);   // clears what each capture still remembers
    resetState();
}

void Engine::resetState()
{
    nv = 0;
    for (auto& b : boosts) { b.hp.reset(); b.peak.reset(); b.running = false; }
    cabConv.reset();
    driveSm.reset (sr, 30.f, 1.f); outSm.reset (sr, 30.f, 1.f);
    cabSm.reset (sr, 30.f, 1.f); powerSm.reset (sr, 25.f, 1.f); gateSm.reset (sr, 20.f, 0.f);
    for (auto* f : { &fBass, &fMid, &fTreble, &fDetail, &fDepth, &fVoiceMid, &fVoiceHi }) f->reset();
    toneDirty = true;
    std::fill (dryLine.begin(), dryLine.end(), 0.f); dryPos = 0;
    dc.reset();
    warm = 0; ampIdle = false;
}

// ----------------------------------------------------------------------------- tone
void Engine::updateTone (const Settings& s, const Route& r, bool snap)
{
    tTgt[T_bass]   = (s.bass - 5.f) * 2.4f;       // low shelf 120 Hz
    tTgt[T_mid]    = (s.mid - 5.f) * 2.0f;        // peak 650 Hz
    tTgt[T_treble] = (s.treble - 5.f) * 2.4f;     // high shelf 3 kHz
    tTgt[T_detail] = (s.detail - 5.f) * 1.8f;     // presence: high shelf 5.5 kHz
    tTgt[T_depth]  = (s.depth - 5.f) * 1.8f;      // resonance: peak 90 Hz
    tTgt[T_voice]  = r.lowVoice ? 1.f : 0.f;
    if (snap) { tCur = tTgt; toneDirty = true; }
}

// ----------------------------------------------------------------------------- the audio
void Engine::process (float* io, int n, const Settings& s)
{
    float pk = 0.f;
    for (int done = 0; done < n;)
    {
        const int len = juce::jmin (maxBlock, n - done);
        processChunk (io + done, len, s);
        for (int i = 0; i < len; ++i) pk = juce::jmax (pk, std::abs (io[done + i]));
        done += len;
    }
    if (pk > outPeak.load (std::memory_order_relaxed)) outPeak.store (pk, std::memory_order_relaxed);
}

void Engine::processChunk (float* x, int n, const Settings& s)
{
    const Route r = route (s.capture, s.highlow, s.voice);

    // the dry signal, delayed like the amp (for POWER off)
    for (int i = 0; i < n; ++i)
    {
        dryLine[(size_t) dryPos] = x[i];
        dryPos = (dryPos + 1) % (int) dryLine.size();
        dry[(size_t) i] = dryLine[(size_t) dryPos];
    }

    // POWER: when it comes back on, the amp runs 200 ms out of sight first (flushes old audio out of the capture and cab)
    float powerT = s.power ? 1.f : 0.f;
    if (s.power && ampIdle) { warm = (int) (sr * 0.2); ampIdle = false; nv = 0; }
    if (warm > 0) { powerT = 0.f; warm -= n; }
    powerSm.set (powerT);
    if (! s.power && powerSm.current() <= 0.f && ! powerSm.isSmoothing())
    {
        ampIdle = true;
        std::copy (dry.begin(), dry.begin() + n, x);
        return;
    }

    // ---- drive into the capture
    // GAIN: 5 = as captured. These captures are very high gain: they only clean up with 36-48 dB less input, so the
    // lower half of the knob goes down to -42 dB on an audio-taper curve (most of its travel where the breakup changes),
    // with a little make-up so the cleaner end doesn't drop away in volume. The upper half adds up to +12 dB.
    const float driveDb = s.gain < 5.f ? -42.f * std::sqrt ((5.f - s.gain) / 5.f) : (s.gain - 5.f) * 2.4f;
    driveSm.set (dbToGain (driveDb));
    const float makeupDb = driveDb < 0.f ? -0.1f * driveDb : 0.f;
    for (int i = 0; i < n; ++i) xd[(size_t) i] = x[i] * driveSm.next();

    // ---- which capture plays, and how loud (crossfades: every voice ramps to its target over 40 ms)
    const float matchG = useLevelMatch ? dbToGain (kMatchDb[r.setting]) : 1.f;
    std::array<float, kBoosts> bT {};
    if (r.boost >= 0) bT[(size_t) r.boost] = 1.f;
    bool found = false;
    for (int v = 0; v < nv; ++v)
    {
        auto& vo = voices[(size_t) v];
        if (vo.cap == r.cap) { vo.wT = 1.f; vo.gT = matchG; vo.bT = bT; found = true; }
        else vo.wT = 0.f;
    }
    if (! found && caps[(size_t) r.cap] != nullptr)
    {
        if (nv == kVoices)
        {
            int drop = 0; for (int v = 1; v < nv; ++v) if (voices[(size_t) v].w < voices[(size_t) drop].w) drop = v;
            voices[(size_t) drop] = voices[(size_t) --nv];
        }
        const bool fresh = nv == 0;
        Voice vo; vo.cap = r.cap; vo.w = fresh ? 1.f : 0.f; vo.wT = 1.f; vo.g = vo.gT = matchG; vo.b = vo.bT = bT;
        voices[(size_t) nv++] = vo;
    }

    // ---- the boosts that any capture is listening to
    for (int b = 0; b < kBoosts; ++b)
    {
        bool need = false;
        for (int v = 0; v < nv; ++v) need |= voices[(size_t) v].b[(size_t) b] > 0.f || voices[(size_t) v].bT[(size_t) b] > 0.f;
        auto& bo = boosts[(size_t) b];
        if (! need) { if (bo.running) { bo.hp.reset(); bo.peak.reset(); bo.running = false; } continue; }
        bo.running = true;
        bo.process (xd.data(), bbuf[(size_t) b].data(), n);
    }

    // ---- the captures
    std::fill (preCab.begin(), preCab.begin() + n, 0.f);
    std::fill (noCab.begin(), noCab.begin() + n, 0.f);
    const float step = 1.f / (float) rampLen;
    auto ramp = [step] (float& cur, float tgt, int len) -> float      // per-sample increment for this block
    {
        const float end = cur < tgt ? juce::jmin (tgt, cur + step * (float) len) : juce::jmax (tgt, cur - step * (float) len);
        const float inc = (end - cur) / (float) len; return inc;
    };
    for (int v = 0; v < nv; ++v)
    {
        auto& vo = voices[(size_t) v];
        auto* eng = caps[(size_t) vo.cap].get();
        const float wInc = ramp (vo.w, vo.wT, n);
        const float gInc = (vo.gT - vo.g) / (float) n * juce::jmin (1.f, (float) n / (float) rampLen);   // eases in over ~40 ms
        std::array<float, kBoosts> bInc {};
        for (int b = 0; b < kBoosts; ++b) bInc[(size_t) b] = ramp (vo.b[(size_t) b], vo.bT[(size_t) b], n);

        // the input this capture hears: the driven signal, crossfaded into the boosts it uses
        std::copy (xd.begin(), xd.begin() + n, vin.begin());
        for (int b = 0; b < kBoosts; ++b)
        {
            float bw = vo.b[(size_t) b]; const float bi = bInc[(size_t) b];
            if (bw <= 0.f && bi <= 0.f) continue;
            const float* bb = bbuf[(size_t) b].data();
            for (int i = 0; i < n; ++i) { bw += bi; vin[(size_t) i] += bw * (bb[i] - xd[(size_t) i]); }
            vo.b[(size_t) b] = std::abs (vo.bT[(size_t) b] - bw) < 1.0e-5f ? vo.bT[(size_t) b] : bw;
        }
        if (eng != nullptr)
        {
            std::copy (vin.begin(), vin.begin() + n, vout.begin());
            eng->process (vout.data(), n);
        }
        else std::fill (vout.begin(), vout.begin() + n, 0.f);

        float* dst = captureInfo (vo.cap).rig ? noCab.data() : preCab.data();
        float w = vo.w, g = vo.g;
        for (int i = 0; i < n; ++i) { w += wInc; g += gInc; dst[i] += vout[(size_t) i] * w * g; }
        vo.w = std::abs (vo.wT - w) < 1.0e-5f ? vo.wT : w;
        vo.g = std::abs (vo.gT - g) < 1.0e-6f ? vo.gT : g;
    }
    for (int v = 0; v < nv;) { if (voices[(size_t) v].w <= 0.f && voices[(size_t) v].wT <= 0.f) voices[(size_t) v] = voices[(size_t) --nv]; else ++v; }

    // ---- the cab, for the amp-only captures (CAB off: they play raw, for your own IR loader)
    std::copy (preCab.begin(), preCab.begin() + n, wet.begin());
    {
        float* ch[1] = { wet.data() };
        juce::dsp::AudioBlock<float> blk (ch, 1, (size_t) n);
        cabConv.process (juce::dsp::ProcessContextReplacing<float> (blk));
    }
    cabSm.set (s.cab ? 1.f : 0.f);
    const float rawTrim = dbToGain (kRawTrimDb);
    gateSm.set (cabReady() || cabMissing ? 1.f : 0.f);            // silent for the moment before the cab IR is in
    for (int i = 0; i < n; ++i)
    {
        const float c = cabSm.next();
        x[i] = noCab[(size_t) i] + c * wet[(size_t) i] + (1.f - c) * rawTrim * preCab[(size_t) i];
    }

    // ---- tone (BASS MID TREBLE DETAIL DEPTH, and the LOW + LOWER voicing), then LEVEL and MASTER
    updateTone (s, r, toneDirty);                                 // (right after a reset: no sweep from flat)
    for (int i0 = 0; i0 < n; i0 += 32)
    {
        const int len = juce::jmin (32, n - i0);
        const float k = 1.f - std::exp (-(float) len / (float) (0.025 * sr));
        bool moved = toneDirty;
        for (int t = 0; t < T_count; ++t)
        {
            float& c = tCur[(size_t) t]; const float tg = tTgt[(size_t) t];
            if (c == tg) continue;
            c += (tg - c) * k;
            if (std::abs (tg - c) < (t == T_voice ? 1.0e-3f : 0.01f)) c = tg;
            moved = true;
        }
        if (moved)
        {
            fBass.set (Biquad::LowShelf, sr, 120.f, 0.7f, tCur[T_bass]);
            fMid.set (Biquad::Peak, sr, 650.f, 0.7f, tCur[T_mid]);
            fTreble.set (Biquad::HighShelf, sr, 3000.f, 0.7f, tCur[T_treble]);
            fDetail.set (Biquad::HighShelf, sr, 5500.f, 0.8f, tCur[T_detail]);
            fDepth.set (Biquad::Peak, sr, 90.f, 1.1f, tCur[T_depth]);
            fVoiceMid.set (Biquad::Peak, sr, 450.f, 0.9f, 3.0f * tCur[T_voice]);
            fVoiceHi.set (Biquad::HighShelf, sr, 3000.f, 0.7f, -2.0f * tCur[T_voice]);
            toneDirty = false;
        }
        for (int i = i0; i < i0 + len; ++i)
        {
            float v = fDepth.process (fBass.process (x[i]));
            v = fTreble.process (fMid.process (v));
            v = fDetail.process (v);
            v = fVoiceHi.process (fVoiceMid.process (v));
            x[i] = v;
        }
    }
    outSm.set (dbToGain ((s.level - 5.f) * 2.4f + (s.master - 5.f) * 3.0f + makeupDb));   // LEVEL +-12 dB, MASTER +-15 dB
    for (int i = 0; i < n; ++i)
    {
        float v = dc.process (x[i]) * outSm.next() * gateSm.next();
        if (! std::isfinite (v)) v = 0.f;
        v = clampf (v, -4.f, 4.f);
        const float p = powerSm.next();
        x[i] = p * v + (1.f - p) * dry[(size_t) i];
    }
}
} // namespace obsamp
