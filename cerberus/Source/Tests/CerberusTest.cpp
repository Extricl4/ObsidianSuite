// =============================================================================
//  CERBERUS · offline engine test (no window). CI runs it on every build.
//      CerberusTest <out folder> [presets.json]
//  Plays a synthetic bass (plucked-string notes, palm mutes and silence) through
//  the whole plugin and fails on: NaN/Inf, blow-ups, silence, a tail that never
//  dies, wrong levels, a broken bypass, a user IR or a saved state that doesn't
//  come back. Writes WAVs of the input and every factory preset for listening.
// =============================================================================
#include <tuple>
#include <limits>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "PluginProcessor.h"
#include "DSP/CabModel.h"
#include <cstdio>

using namespace cerb;

namespace
{
int failures = 0;
juce::StringArray report;

void line (const juce::String& s)       { report.add (s); std::printf ("%s\n", s.toRawUTF8()); std::fflush (stdout); }
void fail (const juce::String& s)       { ++failures; line ("FAIL  " + s); }
void check (bool ok, const juce::String& s) { if (ok) line ("ok    " + s); else fail (s); }

double rmsDb (const float* x, int n)
{
    double e = 0; for (int i = 0; i < n; ++i) e += (double) x[i] * x[i];
    return n > 0 ? 10.0 * std::log10 (e / n + 1e-20) : -200.0;
}
float peakOf (const float* x, int n) { float p = 0; for (int i = 0; i < n; ++i) p = std::max (p, std::abs (x[i])); return p; }

/** A bass DI: Karplus-Strong plucks (peak about -12 dBFS), mutes and silence. Marks where notes play. */
struct Bass { std::vector<float> x; int notesEnd = 0, silenceFrom = 0; };
Bass makeBass (double sr)
{
    Bass b; juce::Random rng (1234);
    auto pluck = [&] (float hz, double secs, float amp, float damp)
    {
        // a soft pick (noise, low-passed twice) in a string whose highs die much faster than its lows
        const int period = juce::jmax (2, (int) std::lround (sr / hz));
        std::vector<float> line ((size_t) period);
        float f1 = 0, f2 = 0;
        for (int i = 0; i < period; ++i)
        {
            const float n = rng.nextFloat() * 2.f - 1.f;
            f1 += 0.12f * (n - f1); f2 += 0.12f * (f1 - f2);
            line[(size_t) i] = f2 * 4.f + (i < 24 ? n * 0.08f : 0.f);
        }
        const int len = (int) (sr * secs);
        int idx = 0; float lp = 0;
        for (int i = 0; i < len; ++i)
        {
            const int nx = (idx + 1) % period;
            const float out = line[(size_t) idx];
            lp += 0.35f * (0.5f * (line[(size_t) idx] + line[(size_t) nx]) - lp);
            line[(size_t) idx] = damp * lp;
            idx = nx;
            const float env = i < 40 ? (float) i / 40.f : 1.f;
            b.x.push_back (out * amp * env);
        }
    };
    const float E1 = 41.2f, A1 = 55.f, G1 = 49.f, D2 = 73.42f, B0 = 30.87f;
    pluck (E1, 1.2, 1.f, 0.9995f); pluck (A1, 0.6, 1.f, 0.999f); pluck (A1, 0.6, 1.f, 0.999f);
    pluck (G1, 0.6, 1.f, 0.999f); pluck (D2, 0.8, 1.f, 0.999f); pluck (B0, 1.0, 1.f, 0.9995f);
    for (int k = 0; k < 8; ++k) pluck (E1, 0.15, 0.8f, 0.990f);          // palm mutes
    // normalise the notes to -12 dBFS peak
    const float pk = peakOf (b.x.data(), (int) b.x.size());
    for (auto& v : b.x) v *= 0.251f / pk;
    b.notesEnd = (int) b.x.size();
    b.silenceFrom = b.notesEnd;
    b.x.resize (b.x.size() + (size_t) (sr * 1.5), 0.f);               // then 1.5 s of silence
    return b;
}

void setDefaults (CerberusProcessor& p)
{
    for (auto* prm : p.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm)) r->setValueNotifyingHost (r->getDefaultValue());
}
void setParam (CerberusProcessor& p, const juce::String& id, float v)
{
    if (auto* r = p.apvts.getParameter (id)) r->setValueNotifyingHost (r->convertTo0to1 (v));
    else fail ("unknown parameter " + id);
}

/** Renders `in` (mono, duplicated to both inputs) through the processor; returns the left output. */
std::vector<float> render (CerberusProcessor& p, const std::vector<float>& in, int block, double* cpuRatio = nullptr, double sr = 48000.0)
{
    p.updateCab (true);
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    // let the new cab IR arrive (the convolution loads it on its own thread) and the knobs settle, then start clean
    juce::Thread::sleep (40);
    for (int k = 0; k < (int) (sr * 0.3) / block; ++k) { buf.clear(); p.processBlock (buf, midi); }
    p.engine.reset();
    std::vector<float> out (in.size(), 0.f);
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
    {
        const int n = (int) std::min<size_t> ((size_t) block, in.size() - pos);
        buf.setSize (2, n, false, false, true);
        for (int c = 0; c < 2; ++c) std::copy (in.data() + pos, in.data() + pos + n, buf.getWritePointer (c));
        p.processBlock (buf, midi);
        std::copy (buf.getReadPointer (0), buf.getReadPointer (0) + n, out.data() + pos);
    }
    if (cpuRatio != nullptr)
    {
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        *cpuRatio = (1000.0 * (double) in.size() / sr) / juce::jmax (0.001, ms);     // x real time
    }
    return out;
}

void writeWav (const juce::File& f, const std::vector<float>& x, double sr)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::FileOutputStream> os (f.createOutputStream());
    if (os == nullptr) return;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), sr, 1, 24, {}, 0));
    if (w == nullptr) return;
    os.release();
    const float* ch[1] = { x.data() };
    w->writeFromFloatArrays (ch, 1, (int) x.size());
}

struct Stats { bool finite = true; float peak = 0; double notesDb = -200, tailDb = -200; };
Stats statsOf (const std::vector<float>& y, const Bass& b, double sr)
{
    Stats s;
    for (float v : y) if (! std::isfinite (v)) { s.finite = false; break; }
    s.peak = peakOf (y.data(), (int) y.size());
    jassert ((int) y.size() >= b.notesEnd);                     // (a render of the whole bass)
    s.notesDb = rmsDb (y.data(), std::min (b.notesEnd, (int) y.size()));
    const int tail0 = std::min ((int) y.size(), b.silenceFrom + (int) (sr * 1.0));
    s.tailDb = rmsDb (y.data() + tail0, std::max (0, (int) y.size() - tail0));
    return s;
}

juce::String db1 (double v) { return juce::String (v, 1) + " dB"; }

/** A synthetic cab IR as WAV bytes (decaying, low-passed noise), for the user-IR test. */
juce::MemoryBlock makeIrWav (double sr, int channels)
{
    const int len = (int) (sr * 0.2);
    juce::AudioBuffer<float> ir (channels, len);
    juce::Random rng (99);
    for (int c = 0; c < channels; ++c)
    {
        float lp = 0;
        for (int i = 0; i < len; ++i)
        {
            lp += 0.15f * ((rng.nextFloat() * 2.f - 1.f) - lp);
            ir.setSample (c, i, lp * std::exp (-(float) i / (float) (sr * 0.02)) * (i == 0 ? 4.f : 1.f));
        }
    }
    juce::MemoryBlock mb;
    {
        auto* mos = new juce::MemoryOutputStream (mb, false);
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (mos, sr, (unsigned) channels, 24, {}, 0));
        w->writeFromAudioSampleBuffer (ir, 0, len);
    }
    return mb;
}

/** Fraction of the output's energy (dB) that is NOT the input tone or its harmonics: aliasing and noise. */
double inharmonicDb (const std::vector<float>& y, double sr, double hz)
{
    constexpr int order = 16, N = 1 << order;
    if ((int) y.size() < N) return 0;
    std::vector<float> d ((size_t) N * 2, 0.f);
    for (int i = 0; i < N; ++i)
    {
        const double t = (double) i / (N - 1), tw = juce::MathConstants<double>::twoPi * t;
        const double w = 0.35875 - 0.48829 * std::cos (tw) + 0.14128 * std::cos (2 * tw) - 0.01168 * std::cos (3 * tw);   // Blackman-Harris
        d[(size_t) i] = (float) (y[y.size() - (size_t) N + (size_t) i] * w);
    }
    juce::dsp::FFT fft (order);
    fft.performFrequencyOnlyForwardTransform (d.data(), true);
    const double df = sr / N;
    std::vector<bool> harm ((size_t) N / 2, false);
    for (int k = 1; k * hz < sr / 2; ++k)
    {
        const int c = (int) std::lround (k * hz / df);
        for (int j = c - 6; j <= c + 6; ++j) if (j >= 0 && j < N / 2) harm[(size_t) j] = true;
    }
    double tot = 0, non = 0;
    for (int b = (int) (20 / df); b < (int) (std::min (20000.0, sr / 2 - 100) / df); ++b)
    {
        const double pw = (double) d[(size_t) b] * d[(size_t) b];
        tot += pw; if (! harm[(size_t) b]) non += pw;
    }
    return 10.0 * std::log10 (non / std::max (tot, 1e-30) + 1e-30);
}

/** Energy above f (dB re the whole signal): how bright / how much grit. */
double aboveDb (const std::vector<float>& y, int n, double sr, double f)
{
    constexpr int order = 15, N = 1 << order;
    double tot = 0, hi = 0;
    juce::dsp::FFT fft (order);
    std::vector<float> d ((size_t) N * 2);
    for (int start = 0; start + N <= n; start += N / 2)
    {
        std::fill (d.begin(), d.end(), 0.f);
        for (int i = 0; i < N; ++i) d[(size_t) i] = y[(size_t) (start + i)] * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (N - 1)));
        fft.performFrequencyOnlyForwardTransform (d.data(), true);
        for (int b = 1; b < N / 2; ++b) { const double pw = (double) d[(size_t) b] * d[(size_t) b]; tot += pw; if (b * sr / N >= f) hi += pw; }
    }
    return 10.0 * std::log10 (hi / std::max (tot, 1e-30) + 1e-30);
}
/** Harmonic distortion of a tone (harmonics 2..15 re the fundamental, dB). */
double thdDb (const std::vector<float>& y, double sr, double hz)
{
    constexpr int order = 16, N = 1 << order;
    if ((int) y.size() < N) return 0;
    std::vector<float> d ((size_t) N * 2, 0.f);
    for (int i = 0; i < N; ++i)
    {
        const double tw = juce::MathConstants<double>::twoPi * (double) i / (N - 1);
        const double w = 0.35875 - 0.48829 * std::cos (tw) + 0.14128 * std::cos (2 * tw) - 0.01168 * std::cos (3 * tw);
        d[(size_t) i] = (float) (y[y.size() - (size_t) N + (size_t) i] * w);
    }
    juce::dsp::FFT fft (order);
    fft.performFrequencyOnlyForwardTransform (d.data(), true);
    const double df = sr / N;
    auto around = [&] (double f) { double e = 0; const int c = (int) std::lround (f / df); for (int j = c - 6; j <= c + 6; ++j) if (j > 0 && j < N / 2) e += (double) d[(size_t) j] * d[(size_t) j]; return e; };
    double h = 0;
    for (int k = 2; k <= 15 && k * hz < sr / 2 - 200; ++k) h += around (k * hz);
    return 10.0 * std::log10 (h / std::max (around (hz), 1e-30) + 1e-30);
}
/** A plucked note made of harmonics (55 Hz, 20 of them, 1/k), the same at every sample rate. */
std::vector<float> makeNote (double rate, double seconds, bool pluck)
{
    std::vector<float> x ((size_t) (rate * seconds));
    juce::Random rng (7);
    std::vector<double> ph (21); for (auto& v : ph) v = rng.nextDouble() * 6.283;
    for (size_t i = 0; i < x.size(); ++i)
    {
        double v = 0;
        for (int k = 1; k <= 20; ++k) v += std::sin (juce::MathConstants<double>::twoPi * 55.0 * k * (double) i / rate + ph[(size_t) k]) / k;
        if (pluck) v *= std::exp (-(double) i / (rate * 1.2));
        x[i] = (float) v;
    }
    const float pk = peakOf (x.data(), (int) x.size());
    for (auto& v : x) v *= 0.251f / pk;
    return x;
}
/** Magnitude of y at frequency f (Hann window, direct DFT). */
double magAt (const float* y, int n, double sr, double f)
{
    double re = 0, im = 0;
    for (int i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / (n - 1)), ph = juce::MathConstants<double>::twoPi * f * i / sr;
        re += y[i] * w * std::cos (ph); im -= y[i] * w * std::sin (ph);
    }
    return std::sqrt (re * re + im * im);
}
/** How far (cents) the note in y is from f0: the pitch whose first 4 harmonics are strongest, +-50 c. */
double centsOff (const float* y, int n, double sr, double f0)
{
    double best = -1, bc = 0;
    for (int c = -50; c <= 50; ++c)
    {
        const double f = f0 * std::pow (2.0, c / 1200.0);
        double sum = 0; for (int k = 1; k <= 4; ++k) sum += magAt (y, n, sr, f * k) / k;
        if (sum > best) { best = sum; bc = c; }
    }
    return bc;
}
/** Where an attack starts: the first sample whose curvature reaches 30% of the largest in [from, from+len). */
int attackAt (const std::vector<float>& y, int from, int len)
{
    float pk = 0;
    for (int i = std::max (2, from); i < std::min ((int) y.size(), from + len); ++i) pk = std::max (pk, std::abs (y[(size_t) i] - 2 * y[(size_t) i - 1] + y[(size_t) i - 2]));
    for (int i = std::max (2, from); i < std::min ((int) y.size(), from + len); ++i) if (std::abs (y[(size_t) i] - 2 * y[(size_t) i - 1] + y[(size_t) i - 2]) > 0.3f * pk) return i;
    return -1;
}
/** A bass line of plucked notes (random-phase harmonics, a pick click at each attack); onsets returned. */
std::vector<float> pluckLine (double rate, const std::vector<double>& f0, const std::vector<double>& len, std::vector<int>& onsets)
{
    juce::Random rng (11);
    std::vector<double> ph (300); for (auto& v : ph) v = rng.nextDouble() * juce::MathConstants<double>::twoPi;
    std::vector<float> x ((size_t) (rate * 0.3), 0.f);
    for (size_t q = 0; q < f0.size(); ++q)
    {
        onsets.push_back ((int) x.size());
        const int n = (int) (len[q] * rate);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / rate; double v = 0;
            for (int k = 1; k * f0[q] < 6000; ++k) v += std::sin (juce::MathConstants<double>::twoPi * k * f0[q] * t + ph[(size_t) k]) / k * std::exp (-t * (1.5 + 0.4 * k));
            v *= std::min (1.0, t / 0.0015) * std::min (1.0, (n - i) / (0.004 * rate));
            if (i < (int) (0.003 * rate)) v += 0.15 * (rng.nextDouble() - 0.5) * (1.0 - i / (0.003 * rate));
            x.push_back ((float) (0.25 * v));
        }
    }
    x.resize (x.size() + (size_t) rate, 0.f);
    return x;
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const auto outDir = cwd.getChildFile (argc > 1 ? argv[1] : "test-out");
    outDir.createDirectory();
    const auto presetsFile = cwd.getChildFile (argc > 2 ? argv[2] : "cerberus/Tests/presets.json");
    const double sr = 48000.0; const int block = 256;

    line ("CERBERUS " + juce::String (CERBERUS_VERSION_STRING) + " engine test");
    const auto bass = makeBass (sr);
    writeWav (outDir.getChildFile ("00-input.wav"), bass.x, sr);
    const double inDb = rmsDb (bass.x.data(), bass.notesEnd);
    line ("input: " + db1 (inDb) + " RMS over the notes, " + juce::String (bass.x.size() / sr, 1) + " s");

    static_assert (sizeof (CerberusProcessor) < 64 * 1024, "keep the plugin object small (hosts and this test may put it on the stack)");
    CerberusProcessor p;
    p.setPlayConfigDetails (2, 2, sr, block);
    p.prepareToPlay (sr, block);
    line ("latency: " + juce::String (p.getLatencySamples()) + " samples");
    check (p.getLatencySamples() >= 0 && p.getLatencySamples() < 400, "latency is small and constant");

    // ---- default
    setDefaults (p);
    double cpu = 0;
    auto y = render (p, bass.x, block, &cpu);
    auto st = statsOf (y, bass, sr);
    const double defDb = st.notesDb;
    writeWav (outDir.getChildFile ("01-default.wav"), y, sr);
    check (st.finite, "default: no NaN/Inf");
    check (st.notesDb > inDb - 12 && st.notesDb < inDb + 9, "default: level " + db1 (st.notesDb) + " (input " + db1 (inDb) + ")");
    check (st.peak < 1.5f, "default: peak " + juce::String (st.peak, 3));
    check (st.tailDb < -70, "default: silence after the notes (" + db1 (st.tailDb) + ")");
    check (p.engine.hasImpulse(), "default: the cab IR is loaded");
    line ("cpu: " + juce::String (cpu, 1) + "x real time (default settings)");
    check (cpu > 1.5, "fast enough to play live");

    // ---- everything off = the bass as it came in (allpass: same level)
    setDefaults (p);
    for (auto id : { "on_gate", "on_low", "on_mid", "on_high", "on_eq", "on_cab" }) setParam (p, id, 0.f);
    y = render (p, bass.x, block);
    st = statsOf (y, bass, sr);
    check (std::abs (st.notesDb - inDb) < 0.6, "all off: same level as the input (" + db1 (st.notesDb - inDb) + ")");
    {
        // and lined up with the reported latency: a click comes out (almost) exactly that late
        std::vector<float> click ((size_t) sr, 0.f); click[1000] = 0.5f;
        y = render (p, click, block);
        const int at = (int) (std::max_element (y.begin(), y.end(), [] (float u, float v) { return std::abs (u) < std::abs (v); }) - y.begin()) - 1000;
        const int L = p.getLatencySamples();
        check (at >= L && at <= L + 8, "all off: a click comes out " + juce::String (at) + " samples late (latency " + juce::String (L) + ")");
    }

    // ---- each band off on its own: still sound, level sane
    for (auto id : { "on_low", "on_mid", "on_high", "on_eq", "on_cab", "on_gate" })
    {
        setDefaults (p); setParam (p, id, 0.f);
        y = render (p, bass.x, block); st = statsOf (y, bass, sr);
        check (st.finite && st.notesDb > inDb - 15 && st.peak < 2.f, juce::String (id) + " off: " + db1 (st.notesDb));
    }

    // ---- factory presets (from the page: Tests/presets.json, written by tools/make_ui.py)
    const auto pj = juce::JSON::parse (presetsFile);
    if (auto* arr = pj.getArray())
    {
        int idx = 2;
        for (auto& pr : *arr)
        {
            setDefaults (p);
            if (auto* o = pr["p"].getDynamicObject()) for (auto& nv : o->getProperties()) setParam (p, nv.name.toString(), (float) (double) nv.value);
            if (auto* o = pr["on"].getDynamicObject()) for (auto& nv : o->getProperties()) setParam (p, "on_" + nv.name.toString(), (bool) nv.value ? 1.f : 0.f);
            if (auto* ir = pr["ir"].getArray(); ir != nullptr && ir->size() == 2) { setParam (p, "irA", (float) (int) (*ir)[0]); setParam (p, "irB", (float) (int) (*ir)[1]); }
            if (auto* ty = pr["ty"].getArray(); ty != nullptr && ty->size() == 2) { setParam (p, "mTyp", (float) (int) (*ty)[0]); setParam (p, "hTyp", (float) (int) (*ty)[1]); }
            setParam (p, "mic", (float) (int) pr.getProperty ("mic", 0));
            y = render (p, bass.x, block); st = statsOf (y, bass, sr);
            const auto name = pr["n"].toString();
            writeWav (outDir.getChildFile (juce::String (idx++).paddedLeft ('0', 2) + "-" + name.toLowerCase().replaceCharacter (' ', '-') + ".wav"), y, sr);
            check (st.finite && st.peak < 2.5f && st.tailDb < -60 && std::abs (st.notesDb - defDb) < 4,
                   "preset " + name + ": " + db1 (st.notesDb) + " (" + db1 (st.notesDb - defDb) + " from Default), peak " + juce::String (st.peak, 2));
        }
        check (arr->size() >= 8, "presets.json has the factory presets (" + juce::String (arr->size()) + ")");
    }
    else fail ("could not read " + presetsFile.getFullPathName());


    // ---- quality: aliasing of the drives (a pure tone at full drive; everything that isn't the tone or its
    //      harmonics is aliasing or noise). High-quality analog-style drives keep this far down.
    {
        std::vector<float> tone ((size_t) (sr * 2.0));
        auto toneAt = [&] (double hz) { for (size_t i = 0; i < tone.size(); ++i) tone[i] = 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (double) i / sr) * std::min (1.f, (float) i / 960.f); };
        setDefaults (p);
        for (auto id : { "on_gate", "on_eq", "on_cab" }) setParam (p, id, 0.f);
        setParam (p, "lX", 60.f); setParam (p, "hX", 300.f); setParam (p, "hDrv", 100.f);
        toneAt (2637.0);
        const double hiAlias = inharmonicDb (render (p, tone, block), sr, 2637.0);
        setDefaults (p);
        for (auto id : { "on_gate", "on_eq", "on_cab" }) setParam (p, id, 0.f);
        setParam (p, "lX", 100.f); setParam (p, "hX", 4000.f); setParam (p, "mDrv", 100.f);
        toneAt (1245.0);
        const double midAlias = inharmonicDb (render (p, tone, block), sr, 1245.0);
        check (hiAlias < -60.0, "aliasing, high drive at max on a 2.6 kHz tone: " + db1 (hiAlias) + " of the output");
        check (midAlias < -60.0, "aliasing, mid drive at max on a 1.2 kHz tone: " + db1 (midAlias) + " of the output");
    }

    // ---- quality: turning a drive up adds distortion, not loudness. Loudness: on the bass. Distortion: the
    //      harmonics a tone in that band (at a typical level for the band) picks up, re the tone (THD).
    for (auto [id, hz, amp] : { std::tuple<const char*, double, float> { "mDrv", 392.0, 0.045f }, { "hDrv", 1318.5, 0.02f } })
    {
        double lo = 1e9, hi = -1e9, prevThd = -1e9, firstThd = 0, lastThd = 0; bool rising = true; juce::String row;
        std::vector<float> tone ((size_t) (sr * 2.0));
        for (size_t i = 0; i < tone.size(); ++i) tone[i] = amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (double) i / sr);
        for (float d : { 0.f, 25.f, 50.f, 75.f, 100.f })
        {
            setDefaults (p); setParam (p, id, d);
            y = render (p, bass.x, block);
            const double l = rmsDb (y.data(), bass.notesEnd);
            for (auto off : { "on_gate", "on_eq", "on_cab" }) setParam (p, off, 0.f);
            const double thd = thdDb (render (p, tone, block), sr, hz);
            lo = std::min (lo, l); hi = std::max (hi, l);
            if (thd < prevThd - 0.1) rising = false;
            prevThd = thd;
            if (d == 0.f) firstThd = thd; else lastThd = thd;
            row << juce::String (d, 0) << "%: " << juce::String (l, 1) << " dB / THD " << juce::String (thd, 1) << " dB   ";
        }
        line ("      " + juce::String (id) + "  " + row);
        check (hi - lo < 4.0, juce::String (id) + " 0..100 %: loudness stays within " + db1 (hi - lo));
        check (rising && lastThd > firstThd + 15.0, juce::String (id) + " 0..100 %: the distortion rises with the knob ("
                                                     + db1 (firstThd) + " -> " + db1 (lastThd) + ")");
    }

    // ---- quality: the low compressor evens out the notes without changing the loudness much
    //      (measured on the low band alone: mids and highs turned all the way down, nothing else on).
    //      "Spread" = how far apart the loud and the quiet moments of the playing are (50 ms windows,
    //      90th minus 10th percentile); the crest (peak over RMS) must not grow: no attack spikes.
    {
        auto spreadDb = [&] (const std::vector<float>& v)
        {
            const int w = (int) (sr * 0.05);
            std::vector<double> lv;
            for (int i = 0; i + w <= bass.notesEnd; i += w) lv.push_back (rmsDb (v.data() + i, w));
            std::sort (lv.begin(), lv.end());
            return lv[(size_t) (lv.size() * 9 / 10)] - lv[(size_t) (lv.size() / 10)];
        };
        double lo = 1e9, hi = -1e9, firstSpread = 0, lastSpread = 0, firstCrest = 0, lastCrest = 0; juce::String row;
        for (float c : { 0.f, 50.f, 100.f })
        {
            setDefaults (p); setParam (p, "lCmp", c);
            setParam (p, "mDrv", 0.f); setParam (p, "hDrv", 0.f); setParam (p, "mLvl", -36.f); setParam (p, "hLvl", -36.f);
            for (auto id : { "on_gate", "on_eq", "on_cab" }) setParam (p, id, 0.f);
            y = render (p, bass.x, block);
            const double l = rmsDb (y.data(), bass.notesEnd);
            const double crest = 20.0 * std::log10 (peakOf (y.data(), bass.notesEnd) + 1e-9) - l, spread = spreadDb (y);
            lo = std::min (lo, l); hi = std::max (hi, l);
            if (c == 0.f) { firstCrest = crest; firstSpread = spread; } else { lastCrest = crest; lastSpread = spread; }
            row << juce::String (c, 0) << "%: " << juce::String (l, 1) << " dB, spread " << juce::String (spread, 1)
                << " dB, crest " << juce::String (crest, 1) << " dB   ";
        }
        line ("      lCmp  " + row);
        check (hi - lo < 3.0, "compression 0..100 %: loudness within " + db1 (hi - lo));
        check (lastSpread < firstSpread * 0.6, "compression 0..100 %: the notes even out (spread " + db1 (firstSpread) + " -> " + db1 (lastSpread) + ")");
        check (lastCrest < firstCrest + 0.5, "compression 0..100 %: no attack spikes (crest " + db1 (firstCrest) + " -> " + db1 (lastCrest) + ")");
    }

    // ---- extremes
    {
        setDefaults (p);
        for (auto [id, v] : std::initializer_list<std::pair<const char*, float>> {
                 { "in", 24 }, { "out", 24 }, { "lCmp", 100 }, { "lLvl", 6 }, { "mDrv", 100 }, { "mLvl", 6 }, { "hDrv", 100 }, { "hLvl", 6 },
                 { "e250", 12 }, { "e500", 12 }, { "e1k", 12 }, { "e1k5", 12 }, { "eHP", 10 }, { "eLP", 22000 }, { "lX", 500 }, { "hX", 300 } })
            setParam (p, id, v);
        y = render (p, bass.x, block); st = statsOf (y, bass, sr);
        check (st.finite && st.peak < 1.0e5f, "everything at max (+66 dB of gain stacked): finite, peak " + juce::String (st.peak, 1));
        setDefaults (p);
        for (auto [id, v] : std::initializer_list<std::pair<const char*, float>> {
                 { "in", -24 }, { "out", -24 }, { "lCmp", 0 }, { "lLvl", -36 }, { "mDrv", 0 }, { "mLvl", -36 }, { "hDrv", 0 }, { "hLvl", -36 },
                 { "e250", -12 }, { "e500", -12 }, { "e1k", -12 }, { "e1k5", -12 }, { "eHP", 160 }, { "eLP", 3000 }, { "lX", 60 }, { "hX", 4000 } })
            setParam (p, id, v);
        y = render (p, bass.x, block); st = statsOf (y, bass, sr);
        check (st.finite, "everything at min: finite (" + db1 (st.notesDb) + ")");
    }

    // ---- random settings
    {
        juce::Random rng (7);
        int bad = 0;
        for (int k = 0; k < 24; ++k)
        {
            setDefaults (p);
            for (const auto& d : paramDefs())
            {
                if (juce::String (d.id) == "in" || juce::String (d.id) == "out") continue;
                const float t = rng.nextFloat();
                float v = d.kind == Kind::Log ? d.min * std::pow (d.max / d.min, t) : d.min + (d.max - d.min) * t;
                if (d.kind == Kind::Choice) v = std::floor (v + 0.5f);
                if (d.kind == Kind::Bool) v = t > 0.25f ? 1.f : 0.f;
                setParam (p, d.id, v);
            }
            std::vector<float> part (bass.x.begin(), bass.x.begin() + (long) (sr * 2.0));
            y = render (p, part, 64 + 61 * (k % 9));
            for (float v : y) if (! std::isfinite (v) || std::abs (v) > 30.f) { ++bad; break; }
        }
        check (bad == 0, "24 random settings and block sizes: finite and bounded (" + juce::String (bad) + " bad)");
    }

    // ---- knobs moving while it plays (no clicks into NaN, no runaway)
    {
        setDefaults (p);
        juce::AudioBuffer<float> buf (2, 128); juce::MidiBuffer midi; bool ok = true; float pk = 0;
        for (size_t pos = 0, k = 0; pos + 128 <= bass.x.size(); pos += 128, ++k)
        {
            const float t = (float) k / 200.f;
            setParam (p, "lX", 60.f * std::pow (500.f / 60.f, 0.5f + 0.5f * std::sin (t * 6.f)));
            setParam (p, "hX", 300.f * std::pow (4000.f / 300.f, 0.5f + 0.5f * std::sin (t * 4.f)));
            setParam (p, "mDrv", 50.f + 50.f * std::sin (t * 9.f));
            setParam (p, "eLP", 3000.f * std::pow (22000.f / 3000.f, 0.5f + 0.5f * std::sin (t * 5.f)));
            setParam (p, "e500", 12.f * std::sin (t * 7.f));
            setParam (p, "irBl", 50.f + 50.f * std::sin (t * 3.f));
            if (k % 8 == 0) p.updateCab (true);
            for (int c = 0; c < 2; ++c) std::copy (bass.x.data() + pos, bass.x.data() + pos + 128, buf.getWritePointer (c));
            p.processBlock (buf, midi);
            for (int i = 0; i < 128; ++i) { const float v = buf.getSample (0, i); if (! std::isfinite (v)) ok = false; pk = std::max (pk, std::abs (v)); }
        }
        check (ok && pk < 4.f, "sweeping crossovers, drive, EQ and blend while playing: peak " + juce::String (pk, 2));
    }

    // ---- the cab: every built-in cab, mic, position and blend
    {
        setDefaults (p);
        int bad = 0; double lo = 1e9, hi = -1e9;
        std::vector<float> part (bass.x.begin(), bass.x.begin() + (long) (sr * 1.5));
        for (int a = 0; a < 6; ++a)
            for (int m = 0; m < 6; m += 2)
            {
                setParam (p, "irA", (float) a); setParam (p, "mic", (float) m);
                setParam (p, "posX", (a % 3) * 0.45f - 0.4f); setParam (p, "posY", (m % 4) * 0.2f - 0.3f);
                setParam (p, "irBl", (float) (a * 20 % 100));
                y = render (p, part, block);
                bool fin = true; for (float v : y) fin = fin && std::isfinite (v);
                const double l = rmsDb (y.data(), (int) part.size());
                if (! fin || peakOf (y.data(), (int) y.size()) > 3.f) ++bad;
                lo = std::min (lo, l); hi = std::max (hi, l);
            }
        check (bad == 0, "18 cab / mic / position / blend combinations: finite");
        check (hi - lo < 9.0, "cab level matching: spread " + db1 (hi - lo));
        // the built-in cabs' impulse responses (default mic), to look at or load elsewhere
        const auto irDir = outDir.getChildFile ("cab-irs");
        irDir.createDirectory();
        for (int a = 0; a < cerb::cab::kNumCabs; ++a)
        {
            cerb::cab::Spec spec; spec.irA = a; spec.blend = 0.f;
            const auto ir = cerb::cab::build (spec, sr);
            writeWav (irDir.getChildFile (juce::String (a + 1) + ".wav"), std::vector<float> (ir.getReadPointer (0), ir.getReadPointer (0) + ir.getNumSamples()), sr);
        }
    }

    // ---- a user IR (24-bit stereo WAV) and the saved state
    {
        setDefaults (p);
        const auto err = p.loadUserIR (0, makeIrWav (44100.0, 2), "Test IR");
        check (err.isEmpty(), "user IR loads (" + (err.isEmpty() ? juce::String ("ok") : err) + ")");
        const auto info = p.userIRInfo (0);
        check (info["n"].toString() == "Test IR" && info["m"].toString().contains ("44.1 kHz"), "user IR info: " + info["m"].toString());
        y = render (p, bass.x, block); st = statsOf (y, bass, sr);
        check (st.finite && st.notesDb > inDb - 15 && st.peak < 3.f, "user IR plays: " + db1 (st.notesDb));
        check (! p.loadUserIR (1, juce::MemoryBlock (juce::String ("not a wav at all, just some text here, long enough to be read").toRawUTF8(), 60), "x").isEmpty(), "a broken file is refused");

        setParam (p, "mDrv", 83.f); setParam (p, "on_eq", 0.f); setParam (p, "lX", 123.f); setParam (p, "irB", 4.f);
        p.setUiState ("{\"cur\":{\"k\":\"f\",\"i\":3}}");
        juce::MemoryBlock state; p.getStateInformation (state);
        CerberusProcessor q; q.setPlayConfigDetails (2, 2, sr, block); q.prepareToPlay (sr, block);
        q.setStateInformation (state.getData(), (int) state.getSize());
        auto rv = [&q] (const char* id) { return q.apvts.getRawParameterValue (id)->load(); };
        check (std::abs (rv ("mDrv") - 83.f) < 0.01f && rv ("on_eq") < 0.5f && std::abs (rv ("lX") - 123.f) < 0.5f && (int) rv ("irB") == 4,
               "saved state: settings come back");
        check (q.userIRInfo (0)["n"].toString() == "Test IR" && q.getUiState() == p.getUiState(), "saved state: the user IR and the page's state come back");
        p.prepareToPlay (sr, block); q.prepareToPlay (sr, block);
        auto y1 = render (p, bass.x, block), y2 = render (q, bass.x, block);
        double diff = 0; for (size_t i = 0; i < y1.size(); ++i) diff = std::max (diff, (double) std::abs (y1[i] - y2[i]));
        check (diff < 1.0e-3, "saved state: sounds the same (max difference " + juce::String (diff, 6) + ")");
        p.clearUserIR (0);
        check (p.userIRInfo (0).isVoid(), "user IR can be cleared");
    }

    // ---- other sample rates and odd block sizes
    for (double rate : { 44100.0, 96000.0 })
        for (int bs : { 33, 1024 })
        {
            CerberusProcessor r; r.setPlayConfigDetails (2, 2, rate, bs); r.prepareToPlay (rate, bs);
            const auto b2 = makeBass (rate);
            auto y2 = render (r, b2.x, bs, nullptr, rate);
            auto s2 = statsOf (y2, b2, rate);
            check (s2.finite && std::abs (s2.notesDb - defDb) < 2.0 && s2.tailDb < -70,
                   juce::String (rate / 1000.0, 1) + " kHz, block " + juce::String (bs) + ": " + db1 (s2.notesDb) + " (" + db1 (s2.notesDb - defDb) + ")");
        }

    // ---- a mono track (one input channel) and a bass on input 2 only
    {
        setDefaults (p);
        p.setPlayConfigDetails (1, 2, sr, block); p.prepareToPlay (sr, block);
        auto y1 = render (p, bass.x, block);
        p.setPlayConfigDetails (2, 2, sr, block); p.prepareToPlay (sr, block);
        juce::AudioBuffer<float> buf (2, block); juce::MidiBuffer midi; std::vector<float> y2 (bass.x.size());
        for (size_t pos = 0; pos + (size_t) block <= bass.x.size(); pos += (size_t) block)
        {
            buf.clear (0, 0, block);
            std::copy (bass.x.data() + pos, bass.x.data() + pos + block, buf.getWritePointer (1));
            p.processBlock (buf, midi);
            std::copy (buf.getReadPointer (0), buf.getReadPointer (0) + block, y2.data() + pos);
        }
        const double a = rmsDb (y1.data(), bass.notesEnd), b = rmsDb (y2.data(), bass.notesEnd);
        check (std::abs (a - defDb) < 0.5, "mono input: same as stereo (" + db1 (a - defDb) + ")");
        check (std::abs (b - defDb) < 1.0, "bass on input 2 only: full level (" + db1 (b - defDb) + ")");
    }

    // =====================================================================================================
    //  STRESS: what players and DAWs actually do
    // =====================================================================================================
    line ("---- stress");
    // a steady note (55 Hz, 20 harmonics, -12 dBFS peak)
    const auto note = makeNote (sr, 3.2, false);
    struct Change { int at; juce::String id; float v; };
    // plays `in` from the first sample (no warm-up), moving parameters at the given samples as the page / a DAW would
    auto play = [&] (CerberusProcessor& q, const std::vector<float>& in, const std::vector<Change>& ch, int bs)
    {
        juce::AudioBuffer<float> buf (2, bs); juce::MidiBuffer midi;
        std::vector<float> out (in.size(), 0.f);
        for (size_t pos = 0; pos < in.size(); pos += (size_t) bs)
        {
            bool cabMoved = false;
            for (auto& c : ch)
                if (c.at >= (int) pos && c.at < (int) pos + bs)
                {
                    setParam (q, c.id, c.v);
                    cabMoved = cabMoved || c.id == "irA" || c.id == "irB" || c.id == "irBl" || c.id == "mic" || c.id == "posX" || c.id == "posY" || c.id == "mDist";
                }
            if (cabMoved) q.updateCab (true);      // (the plugin's timer does this)
            const int n = (int) std::min<size_t> ((size_t) bs, in.size() - pos);
            buf.setSize (2, n, false, false, true);
            for (int c = 0; c < 2; ++c) std::copy (in.data() + pos, in.data() + pos + n, buf.getWritePointer (c));
            q.processBlock (buf, midi);
            std::copy (buf.getReadPointer (0), buf.getReadPointer (0) + n, out.data() + pos);
        }
        return out;
    };
    auto d2max = [] (const std::vector<float>& y, double a, double b, double rate)
    {
        float m = 0;
        for (int i = std::max (2, (int) (a * rate)); i < std::min ((int) y.size(), (int) (b * rate)); ++i)
            m = std::max (m, std::abs (y[(size_t) i] - 2.f * y[(size_t) i - 1] + y[(size_t) i - 2]));
        return (double) m;
    };

    // ---- moving any control while a note rings: no clicks or zipper (a click = the sample-to-sample
    //      curvature jumping above what the sound has before and after the move)
    {
        struct Move { const char* id; float a, b; };
        const Move moves[] = {
            { "in", 0, 12 }, { "out", 0, 12 }, { "lCmp", 0, 100 }, { "lX", 200, 60 }, { "lX", 200, 500 }, { "lLvl", -12, 6 },
            { "mDrv", 0, 100 }, { "mLvl", -12, -36 }, { "hDrv", 0, 100 }, { "hX", 800, 300 }, { "hX", 800, 4000 }, { "hLvl", -12, 6 },
            { "eHP", 40, 160 }, { "e250", 0, 12 }, { "e500", 0, -12 }, { "e1k", 0, 12 }, { "e1k5", 0, 12 }, { "eLP", 8100, 3000 },
            { "on_low", 1, 0 }, { "on_mid", 1, 0 }, { "on_high", 1, 0 }, { "on_eq", 1, 0 }, { "on_cab", 1, 0 }, { "on_gate", 1, 0 },
            { "irA", 0, 3 }, { "irBl", 0, 100 }, { "mic", 0, 5 }, { "posX", 0.34f, -0.8f }, { "mDist", 20, 100 } };
        int clicky = 0; juce::String worst; double worstDb = -99;
        for (auto& mv : moves)
        {
            setDefaults (p); setParam (p, mv.id, mv.a); p.prepareToPlay (sr, block); render (p, std::vector<float> (4800, 0.f), block);
            const auto y = play (p, note, { { (int) sr, mv.id, mv.b }, { (int) (sr * 2), mv.id, mv.a } }, block);
            const double before = d2max (y, 0.5, 0.97, sr), trans = d2max (y, 0.99, 1.3, sr), after = d2max (y, 1.35, 1.95, sr);
            const double trans2 = d2max (y, 1.99, 2.3, sr), after2 = d2max (y, 2.35, 3.15, sr);
            const double clickDb = 20.0 * std::log10 (std::max (trans / std::max (std::max (before, after), 1e-9), trans2 / std::max (std::max (after, after2), 1e-9)));
            const juce::String what = juce::String (mv.id) + " " + juce::String (mv.a, 2) + " <-> " + juce::String (mv.b, 2);
            if (clickDb > worstDb) { worstDb = clickDb; worst = what; }
            if (clickDb > 4.0) { ++clicky; line ("      click: " + what + "  +" + juce::String (clickDb, 1) + " dB"); }
        }
        check (clicky == 0, "moving controls while playing: no clicks (worst: " + worst + ", " + juce::String (worstDb, 1) + " dB)");
    }

    // ---- a DAW bounce: the saved settings arrive, then prepare, then the very first sample plays.
    //      Must sound like the same settings a second into playback (no knobs gliding in, no cab fading in).
    {
        auto presetTo = [&] (CerberusProcessor& q)
        {
            setDefaults (q);
            for (auto [id, v] : std::initializer_list<std::pair<const char*, float>> {
                     { "in", 2 }, { "lCmp", 75 }, { "lX", 150 }, { "lLvl", -10 }, { "mDrv", 70 }, { "hDrv", 85 }, { "hX", 1300 },
                     { "eHP", 35 }, { "e500", -4 }, { "e1k5", 4 }, { "eLP", 9000 }, { "irA", 4 }, { "mic", 1 }, { "out", -1.5f } })
                setParam (q, id, v);
        };
        CerberusProcessor a; a.setPlayConfigDetails (2, 2, sr, block); presetTo (a); a.prepareToPlay (sr, block);
        const auto y1 = play (a, bass.x, {}, block);
        CerberusProcessor b; b.setPlayConfigDetails (2, 2, sr, block); b.prepareToPlay (sr, block); presetTo (b);
        const auto y2 = render (b, bass.x, block);
        const int n = (int) (sr * 0.15);
        double e = 0, d = 0;
        for (int i = 0; i < n; ++i) { e += (double) y2[(size_t) i] * y2[(size_t) i]; d += (double) (y1[(size_t) i] - y2[(size_t) i]) * (y1[(size_t) i] - y2[(size_t) i]); }
        const double diffDb = 10.0 * std::log10 (d / std::max (e, 1e-20) + 1e-20);
        check (diffDb < -40.0, "first 150 ms of a bounce = the settled sound (difference " + db1 (diffDb) + ")");
    }

    // ---- every common sample rate: same level, same sound, fast enough (a test note that is the same at every rate)
    {
        double lo = 1e9, hi = -1e9; juce::String row; bool ok = true;
        for (double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
        {
            CerberusProcessor r; r.setPlayConfigDetails (2, 2, rate, 512); r.prepareToPlay (rate, 512);
            auto nt = makeNote (rate, 2.5, true);
            nt.resize (nt.size() + (size_t) (rate * 0.5), 0.f);
            const int nEnd = (int) (rate * 2.5);
            double c = 0;
            auto y2 = render (r, nt, 512, &c, rate);
            bool fin = true; for (float v : y2) fin = fin && std::isfinite (v);
            const double l = rmsDb (y2.data(), nEnd);
            ok = ok && fin && c > 2.0;
            lo = std::min (lo, l); hi = std::max (hi, l);
            row << juce::String (rate / 1000.0, 1) << "k: " << juce::String (l, 1) << " dB, " << juce::String (c, 1) << "x, lat " << juce::String (r.getLatencySamples()) << "   ";
            for (auto id : { "on_gate", "on_low", "on_mid", "on_high", "on_eq", "on_cab" }) setParam (r, id, 0.f);
            auto y3 = render (r, nt, 512, nullptr, rate);
            const double off = rmsDb (y3.data(), nEnd) - rmsDb (nt.data(), nEnd);
            if (std::abs (off) > 0.2) { ok = false; row << "(all off " << juce::String (off, 2) << " dB!) "; }
        }
        line ("      " + row);
        check (ok && hi - lo < 0.5, "44.1 .. 192 kHz: same level (spread " + db1 (hi - lo) + "), all off = input, > 2x real time");
    }

    // ---- a broken sample from the host (NaN / Inf): no lasting damage, no long dropout
    {
        setDefaults (p); p.prepareToPlay (sr, block);
        auto x = note;
        x[(size_t) sr] = std::numeric_limits<float>::quiet_NaN();
        x[(size_t) (sr * 1.5)] = std::numeric_limits<float>::infinity();
        const auto y = play (p, x, {}, block);
        int zeros = 0; bool finite = true;
        for (int i = (int) (sr * 0.5); i < (int) (sr * 3.0); ++i) { finite = finite && std::isfinite (y[(size_t) i]); if (y[(size_t) i] == 0.f) ++zeros; }
        const double after = rmsDb (y.data() + (int) (sr * 2.0), (int) (sr * 1.0)), before = rmsDb (y.data() + (int) (sr * 0.5), (int) (sr * 0.45));
        check (finite && zeros < 64 && std::abs (after - before) < 1.0,
               "NaN / Inf in the input: output stays finite, " + juce::String (zeros) + " silent samples, level after " + db1 (after - before));
    }

    // ---- no DC from the asymmetric drives (EQ and cab off, so nothing hides it)
    {
        setDefaults (p);
        for (auto [id, v] : std::initializer_list<std::pair<const char*, float>> { { "mDrv", 100 }, { "hDrv", 100 }, { "on_eq", 0 }, { "on_cab", 0 }, { "mLvl", 6 }, { "hLvl", 6 } })
            setParam (p, id, v);
        const auto y = render (p, note, block);
        double mean = 0; const int a = (int) (sr * 0.5), b = (int) (sr * 3.0);
        for (int i = a; i < b; ++i) mean += y[(size_t) i];
        mean /= (b - a);
        const double dcDb = 20.0 * std::log10 (std::abs (mean) + 1e-12) - rmsDb (y.data() + a, b - a);
        check (dcDb < -40.0, "full drive: DC offset " + db1 (dcDb) + " re the signal");
    }

    // ---- the gate on a slowly dying note over hum: opens on the pick, never chatters, shuts in the hum.
    //      Measured against the same render with the gate off (same path, so the crossovers' phase cancels out).
    {
        std::vector<float> x ((size_t) (sr * 5.0), 0.f);
        juce::Random rng (3);
        for (auto& v : x) v = (rng.nextFloat() * 2.f - 1.f) * 0.00087f;         // about -66 dBFS RMS of hiss/hum
        const int on = (int) (sr * 0.5), len = (int) (sr * 3.0);
        for (int i = 0; i < len; ++i) x[(size_t) (on + i)] += note[(size_t) i] * std::exp (-(float) i / (float) (0.8 * sr));
        auto gateRun = [&] (bool gateOn)
        {
            setDefaults (p);
            for (auto id : { "on_low", "on_mid", "on_high", "on_eq", "on_cab" }) setParam (p, id, 0.f);
            setParam (p, "gate", -60.f); setParam (p, "on_gate", gateOn ? 1.f : 0.f);
            p.prepareToPlay (sr, block);
            return play (p, x, {}, block);
        };
        const auto y = gateRun (true), ref = gateRun (false);
        const int w = (int) (sr * 0.005);
        int reopen = 0; bool wasShut = false; double attack = 0, attackRef = 0;
        for (int i = on; i + w < (int) x.size(); i += w)
        {
            const double g = rmsDb (y.data() + i, w) - rmsDb (ref.data() + i, w);
            if (g < -10.0) wasShut = true;
            else if (wasShut && g > -3.0) { ++reopen; wasShut = false; }
        }
        const int a0 = on - (int) (sr * 0.002), a1 = on + (int) (sr * 0.010);     // the pick attack, as it comes out
        for (int i = a0; i < a1; ++i) { attack += (double) y[(size_t) i] * y[(size_t) i]; attackRef += (double) ref[(size_t) i] * ref[(size_t) i]; }
        const double attackDb = 10.0 * std::log10 (attack / std::max (attackRef, 1e-20));
        const double tail = rmsDb (y.data() + (int) (sr * 3.7), (int) (sr * 1.2));
        check (reopen == 0 && tail < -90.0 && attackDb > -1.0,
               "gate: no chatter (" + juce::String (reopen) + " re-opens), shut in the hum 0.2 s after the note (" + db1 (tail)
               + "), pick attack kept (" + db1 (attackDb) + ")");
    }

    // ---- silence for a long time: no CPU creep (denormals)
    {
        setDefaults (p); p.prepareToPlay (sr, block);
        double c1 = 0, c2 = 0;
        render (p, note, block, &c1);
        std::vector<float> quiet ((size_t) (sr * 10.0), 0.f);
        std::copy (note.begin(), note.begin() + (long) sr, quiet.begin());
        render (p, quiet, block, &c2);
        check (c2 > c1 * 0.7, "a long silence costs no more CPU than playing (" + juce::String (c1, 1) + "x playing, " + juce::String (c2, 1) + "x with silence)");
    }

    // ---- a user IR at another rate: resampled band-limited (no folded-back top), same gain
    {
        const double from = 96000.0;
        std::vector<float> body ((size_t) (from * 0.1), 0.f), tone (body.size(), 0.f);
        for (size_t i = 0; i < body.size(); ++i) body[i] = 0.3f * std::exp (-(float) i / (float) (from * 0.01));      // a body with a DC gain
        for (int i = 0; i < 2000; ++i) tone[(size_t) (500 + i)] = 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * 30000.0 * i / from)
                                                                 * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / 1999.f));
        auto both = body; for (size_t i = 0; i < both.size(); ++i) both[i] += tone[i];
        const auto yb = cerb::cab::resample (body, from, 48000.0), yy = cerb::cab::resample (both, from, 48000.0);
        double sx = 0, sy = 0, eTone = 0, eFold = 0;
        for (float v : body) sx += v;
        for (float v : yb) sy += v;
        for (float v : tone) eTone += (double) v * v;
        for (size_t i = 0; i < yy.size(); ++i) eFold += (double) (yy[i] - yb[i]) * (yy[i] - yb[i]) * 2.0;   // (x2: half the samples)
        const double foldDb = 10.0 * std::log10 (eFold / eTone + 1e-30), gainDb = 20.0 * std::log10 (std::abs (sy / sx));
        check (foldDb < -60.0 && std::abs (gainDb) < 0.1 && std::abs ((double) yb.size() - body.size() * 0.5) < 2,
               "96 kHz IR played at 48 kHz: a 30 kHz part doesn't fold back (" + db1 (foldDb) + "), same gain (" + juce::String (gainDb, 3) + " dB)");
    }

    // ---- the IR library: a preset asking for its IR by name gets it back (in a fresh instance)
    {
        CerberusProcessor a; a.setPlayConfigDetails (2, 2, sr, block); a.prepareToPlay (sr, block);
        const juce::String nm ("CERBERUS test IR 1x15");
        const auto err = a.loadUserIR (1, makeIrWav (48000.0, 1), nm);
        const auto f = CerberusProcessor::irLibraryFile (nm);
        CerberusProcessor b; b.setPlayConfigDetails (2, 2, sr, block); b.prepareToPlay (sr, block);
        const auto err2 = b.loadLibraryIR (1, nm);
        const auto err3 = b.loadLibraryIR (0, "no such IR here");
        check (err.isEmpty() && f.existsAsFile() && err2.isEmpty() && b.userIRInfo (1)["n"].toString() == nm && err3.isNotEmpty(),
               "IR library: kept on load, found again by name (" + f.getParentDirectory().getFullPathName() + ")");
        f.deleteFile();
    }

    // ---- the DAW stops / jumps: reset() clears every tail at the next block; tail length covers the IR
    {
        setDefaults (p); p.prepareToPlay (sr, block);
        play (p, note, {}, block);
        p.reset();
        const auto y = play (p, std::vector<float> ((size_t) block * 4, 0.f), {}, block);
        const double after = rmsDb (y.data(), (int) y.size());
        check (after < -120.0 && p.getTailLengthSeconds() > 0.08, "host reset: silence at once (" + db1 (after) + "), tail "
               + juce::String (p.getTailLengthSeconds(), 2) + " s");
    }

    // =====================================================================================================
    //  DRIVE TYPES (0.3.0): Tube, Overdrive, Grind, Fuzz on both bands
    // =====================================================================================================
    line ("---- drive types");
    {
        const char* typeNames[] = { "Tube", "Overdrive", "Grind", "Fuzz" };
        for (int band = 0; band < 2; ++band)
            for (int t = 0; t < 4; ++t)
            {
                const char* drvId = band == 0 ? "mDrv" : "hDrv";
                const char* typId = band == 0 ? "mTyp" : "hTyp";
                const double hz = band == 0 ? 392.0 : 1318.5; const float amp = band == 0 ? 0.045f : 0.02f;
                std::vector<float> tone ((size_t) (sr * 2.0));
                for (size_t i = 0; i < tone.size(); ++i) tone[i] = amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (double) i / sr);
                double lo = 1e9, hi = -1e9, prev = -1e9, first = 0, last = 0; bool rising = true; juce::String row;
                for (float d : { 0.f, 25.f, 50.f, 75.f, 100.f })
                {
                    setDefaults (p); setParam (p, typId, (float) t); setParam (p, drvId, d);
                    y = render (p, bass.x, block);
                    const double l = rmsDb (y.data(), bass.notesEnd);
                    for (auto off : { "on_gate", "on_eq", "on_cab" }) setParam (p, off, 0.f);
                    const double thd = thdDb (render (p, tone, block), sr, hz);
                    lo = std::min (lo, l); hi = std::max (hi, l);
                    if (thd < prev - 0.1) rising = false;
                    prev = thd; if (d == 0.f) first = thd; else last = thd;
                    row << juce::String (d, 0) << "%: " << juce::String (l, 1) << "/" << juce::String (thd, 0) << "  ";
                }
                // full drive: no aliasing, no DC
                setDefaults (p); setParam (p, typId, (float) t); setParam (p, drvId, 100.f);
                for (auto off : { "on_gate", "on_eq", "on_cab" }) setParam (p, off, 0.f);
                if (band == 0) { setParam (p, "lX", 100.f); setParam (p, "hX", 4000.f); } else { setParam (p, "lX", 60.f); setParam (p, "hX", 300.f); }
                std::vector<float> at ((size_t) (sr * 2.0));
                const double ahz = band == 0 ? 1245.0 : 2637.0;
                for (size_t i = 0; i < at.size(); ++i) at[i] = 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * ahz * (double) i / sr);
                const double alias = inharmonicDb (render (p, at, block), sr, ahz);
                setDefaults (p); setParam (p, typId, (float) t); setParam (p, drvId, 100.f);
                for (auto off : { "on_eq", "on_cab" }) setParam (p, off, 0.f);
                const auto yd = render (p, note, block);
                double mean = 0; const int a0 = (int) (sr * 0.5), a1 = (int) (sr * 3.0);
                for (int i = a0; i < a1; ++i) mean += yd[(size_t) i];
                mean /= (a1 - a0);
                const double dc = 20.0 * std::log10 (std::abs (mean) + 1e-12) - rmsDb (yd.data() + a0, a1 - a0);
                line ("      " + juce::String (band == 0 ? "MID " : "HIGH ") + typeNames[t] + ":  " + row + " (dB / THD)");
                check (hi - lo < 4.0 && rising && last > first + 15.0 && alias < -60.0 && dc < -40.0,
                       juce::String (band == 0 ? "MID " : "HIGH ") + typeNames[t] + ": loudness within " + db1 (hi - lo) + ", distortion "
                       + db1 (first) + " -> " + db1 (last) + ", aliasing " + db1 (alias) + ", DC " + db1 (dc));
            }
        // switching TYPE while a note rings: no click
        int clicky = 0; double worst = -99;
        for (auto [id, a, b] : { std::tuple<const char*, float, float> { "mTyp", 0, 1 }, { "mTyp", 0, 3 }, { "hTyp", 2, 1 }, { "hTyp", 2, 3 }, { "hTyp", 2, 0 } })
        {
            setDefaults (p); setParam (p, "mDrv", 70.f); setParam (p, "hDrv", 70.f); setParam (p, id, a); p.prepareToPlay (sr, block);
            const auto yy = play (p, note, { { (int) sr, id, b }, { (int) (sr * 2), id, a } }, block);
            const double before = d2max (yy, 0.5, 0.97, sr), trans = d2max (yy, 0.99, 1.3, sr), after = d2max (yy, 1.35, 1.95, sr);
            const double trans2 = d2max (yy, 1.99, 2.3, sr), after2 = d2max (yy, 2.35, 3.15, sr);
            const double c = 20.0 * std::log10 (std::max (trans / std::max (before, after), trans2 / std::max (after, after2)));
            worst = std::max (worst, c); if (c > 4.0) ++clicky;
        }
        check (clicky == 0, "switching drive TYPE while playing: no clicks (worst " + juce::String (worst, 1) + " dB)");
    }

    // =====================================================================================================
    //  TRANSPOSE (0.3.0)
    // =====================================================================================================
    line ("---- transpose");
    {
        const std::vector<double> f0s { 41.2, 55.0, 73.4, 98.0, 61.7, 46.2 }, lens { 0.9, 0.55, 0.6, 0.45, 0.7, 0.8 };
        std::vector<int> onsets;
        const auto line6 = pluckLine (sr, f0s, lens, onsets);
        juce::String row; bool pitchOk = true, timeOk = true; double worstC = 0, worstT = 0;
        for (int st : { -12, -7, -5, -2, -1, 1, 3, 7, 12 })
        {
            setDefaults (p);
            for (auto id : { "on_gate", "on_low", "on_mid", "on_high", "on_eq", "on_cab" }) setParam (p, id, 0.f);
            setParam (p, "trans", (float) st);
            p.prepareToPlay (sr, block);
            const auto yy = play (p, line6, {}, block);
            const int L = p.getLatencySamples();
            const double r = std::pow (2.0, st / 12.0);
            double cw = 0, tw = 0;
            for (size_t q = 0; q < onsets.size(); ++q)
            {
                const int a = onsets[q] + L + (int) (0.12 * sr);
                cw = std::max (cw, std::abs (centsOff (yy.data() + a, (int) (0.3 * sr), sr, f0s[q] * r)));
                const int ai = attackAt (line6, onsets[q] - 240, 480), ao = attackAt (yy, onsets[q] + L - 480, 960);
                tw = std::max (tw, std::abs ((double) (ao - ai - L)) / sr * 1000.0);
            }
            worstC = std::max (worstC, cw); worstT = std::max (worstT, tw);
            pitchOk = pitchOk && cw <= 5.0; timeOk = timeOk && tw <= 1.0;          // (5 cents: far below what anyone hears)
            row << (st > 0 ? "+" : "") << st << ": " << juce::String (cw, 0) << " c, " << juce::String (tw, 2) << " ms, lat "
                << juce::String (1000.0 * (L - 65) / sr, 1) << " ms   ";
        }
        line ("      " + row);
        check (pitchOk, "TRANSPOSE -12..+12: every note in tune (worst " + juce::String (worstC, 0) + " cents)");
        check (timeOk, "TRANSPOSE: every pick attack exactly the reported latency late (worst " + juce::String (worstT, 2) + " ms off)");

        // only the shifted notes come out: nothing above their own spectrum (splices would put it there)
        {
            setDefaults (p);
            for (auto id : { "on_gate", "on_low", "on_mid", "on_high", "on_eq", "on_cab" }) setParam (p, id, 0.f);
            setParam (p, "trans", -5.f); p.prepareToPlay (sr, block);
            const auto yy = play (p, line6, {}, block);
            juce::dsp::IIR::Filter<float> h1, h2;
            const auto c = juce::dsp::IIR::Coefficients<float>::makeHighPass (sr, 6000.0 * std::pow (2.0, -5 / 12.0) * 1.15);
            h1.coefficients = c; h2.coefficients = c;
            std::vector<float> hp (yy.size()); for (size_t i = 0; i < yy.size(); ++i) hp[i] = h2.processSample (h1.processSample (yy[i]));
            double worstDb = -200;
            const int L = p.getLatencySamples();
            for (size_t q = 0; q < onsets.size(); ++q)
            {
                const int a = onsets[q] + L + (int) (0.1 * sr), b = onsets[q] + L + (int) ((lens[q] - 0.06) * sr);
                const double sig = rmsDb (yy.data() + a, b - a);
                for (int i = a; i + 96 < b; i += 96) worstDb = std::max (worstDb, rmsDb (hp.data() + i, 96) - sig);
            }
            check (worstDb < -40.0, "TRANSPOSE -5: splices leave nothing above the notes (worst 2 ms: " + db1 (worstDb) + " re the note)");
        }

        // switched on and off while playing: latency reported each way, no click (it fades)
        {
            setDefaults (p); p.prepareToPlay (sr, block);
            const int l0 = p.getLatencySamples();
            auto yy = play (p, note, { { (int) sr, "trans", -5.f } }, block);
            const int l1 = p.getLatencySamples();
            const double c1 = 20.0 * std::log10 (d2max (yy, 0.99, 1.1, sr) / std::max (d2max (yy, 0.5, 0.97, sr), d2max (yy, 1.2, 1.9, sr)));
            yy = play (p, note, { { (int) sr, "trans", 0.f } }, block);
            const int l2 = p.getLatencySamples();
            const double c2 = 20.0 * std::log10 (d2max (yy, 0.99, 1.1, sr) / std::max (d2max (yy, 0.5, 0.97, sr), d2max (yy, 1.2, 1.9, sr)));
            yy = play (p, note, { { (int) sr, "trans", -5.f }, { (int) (sr * 1.5), "trans", -9.f } }, block);    // a turn within "down": instant
            const int l3 = p.getLatencySamples();
            bool fin = true; for (float v : yy) fin = fin && std::isfinite (v);
            check (l1 > l0 && l2 == l0 && l3 == l1 && fin && c1 < 4.0 && c2 < 4.0,
                   "TRANSPOSE on/off while playing: latency " + juce::String (l0) + " -> " + juce::String (l1) + " -> " + juce::String (l2)
                   + ", no clicks (" + juce::String (c1, 1) + " / " + juce::String (c2, 1) + " dB)");
        }

        // a bounce with TRANSPOSE on starts settled (latency known before the first sample)
        {
            CerberusProcessor a; a.setPlayConfigDetails (2, 2, sr, block); setDefaults (a); setParam (a, "trans", -2.f); a.prepareToPlay (sr, block);
            const int la = a.getLatencySamples();
            const auto ya = play (a, line6, {}, block);
            const int ao = attackAt (ya, onsets[0] + la - 480, 960), ai = attackAt (line6, onsets[0] - 240, 480);
            double c = 0;
            render (a, bass.x, block, &c);
            check (std::abs (ao - ai - la) <= sr * 0.001 && c > 4.0,
                   "TRANSPOSE in a bounce: right latency from the first sample (" + juce::String (la) + "), CPU " + juce::String (c, 1) + "x real time");
        }
    }

    line (failures == 0 ? "ALL PASSED" : juce::String (failures) + " FAILED");
    outDir.getChildFile ("report.txt").replaceWithText (report.joinIntoString ("\n") + "\n");
    return failures == 0 ? 0 : 1;
}
