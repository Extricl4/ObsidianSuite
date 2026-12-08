// =============================================================================
//  ObsidianTest: plays guitar through OBSIDIAN offline and checks that
//   * all 9 captures and the cab are in the plugin and load
//   * each of the 20 switch settings plays the capture it should, and sounds different from the others
//   * every setting is level matched (within 1 dB)
//   * every knob does what it says, at both ends
//   * POWER passes the dry signal, CAB only affects the amp-only captures
//   * flipping switches while playing doesn't click
//   * other sample rates and block sizes, saved state, no NaN or blow-ups
//      ObsidianTest <out folder>            (writes the report and demo WAVs there)
//      ObsidianTest <out folder> --measure  (prints the level-match table for Engine.cpp)
// =============================================================================
#include <juce_audio_formats/juce_audio_formats.h>
#include "PluginProcessor.h"

using namespace obsamp;

namespace
{
int failures = 0;
juce::StringArray report;
void log (const juce::String& s)                  { report.add (s); std::cout << s << std::endl; }
void check (bool ok, const juce::String& what)    { log ((ok ? "  ok    " : "  FAIL  ") + what); if (! ok) ++failures; }

/** A guitar-ish DI: Karplus-Strong plucks, palm-muted chugs and ringing chords, always the same. */
std::vector<float> guitar (double sr, double seconds, uint32_t seed = 12345u)
{
    const int n = (int) (sr * seconds);
    std::vector<float> out ((size_t) n, 0.f);
    struct Pluck { std::vector<float> line; int pos = 0; float damp = 0.996f; int start = 0; float mute = 1.f; };
    std::vector<Pluck> ps;
    auto add = [&] (double t, float f, float amp, bool mute)
    {
        Pluck p; const int len = juce::jmax (2, (int) (sr / f)); p.line.resize ((size_t) len);
        for (auto& v : p.line) { seed = seed * 1664525u + 1013904223u; v = ((float) (seed >> 9) * (1.f / 8388608.f) * 2.f - 1.f) * amp; }
        for (int k = 0; k < 2; ++k) for (int i = 0; i < len; ++i) p.line[(size_t) i] = 0.5f * (p.line[(size_t) i] + p.line[(size_t) ((i + 1) % len)]);
        p.start = (int) (t * sr); p.damp = mute ? 0.985f : 0.997f; ps.push_back (std::move (p));
    };
    const float E = 82.41f, F = 87.31f, G = 98.f, A = 110.f;
    double t = 0.0;
    while (t < seconds)
    {
        for (int i = 0; i < 8 && t < seconds; ++i, t += 0.125) add (t, E, 0.55f, true);                 // chugs
        for (float r : { E, G, A, F })
        {
            for (float m : { 1.f, 1.5f, 2.f }) add (t, r * m, 0.3f, false);                             // power chords
            t += 0.5;
        }
    }
    for (auto& p : ps)
    {
        const int len = (int) p.line.size();
        for (int i = p.start, k = 0; i < n && k < (int) (sr * 1.2); ++i, ++k)
        {
            const int nx = (p.pos + 1) % len;
            const float y = p.line[(size_t) p.pos];
            p.line[(size_t) p.pos] = p.damp * 0.5f * (y + p.line[(size_t) nx]);
            p.pos = nx;
            out[(size_t) i] += y;
        }
    }
    return out;
}

double rmsDb (const std::vector<float>& x, size_t from, size_t to = 0)
{
    if (to == 0 || to > x.size()) to = x.size();
    double acc = 0; for (size_t i = from; i < to; ++i) acc += (double) x[i] * x[i];
    return 10.0 * std::log10 (juce::jmax (1.0e-20, acc / (double) juce::jmax ((size_t) 1, to - from)));
}
/** Loudness (dB, K-weighted like a LUFS meter: ears hear treble as louder), for level matching. */
double loudDb (const std::vector<float>& x, size_t from, double sr = 48000.0)
{
    obs::dsp::Biquad shelf, hp; shelf.set (obs::dsp::Biquad::HighShelf, sr, 1681.f, 0.707f, 4.0f); hp.set (obs::dsp::Biquad::HP, sr, 38.f, 0.5f);
    double acc = 0; for (size_t i = 0; i < x.size(); ++i) { const float v = hp.process (shelf.process (x[i])); if (i >= from) acc += (double) v * v; }
    return 10.0 * std::log10 (juce::jmax (1.0e-20, acc / (double) (x.size() - from)));
}
/** Energy (dB) in one band, by a band-pass made of two biquads. */
double bandDb (const std::vector<float>& x, double sr, float lo, float hi, size_t from)
{
    obs::dsp::Biquad a, a2, b, b2;                                   // 4th order each side, so louder bands next door don't leak in
    a.set (obs::dsp::Biquad::HP, sr, lo, 0.54f); a2.set (obs::dsp::Biquad::HP, sr, lo, 1.31f);
    b.set (obs::dsp::Biquad::LP, sr, hi, 0.54f); b2.set (obs::dsp::Biquad::LP, sr, hi, 1.31f);
    double acc = 0; for (size_t i = 0; i < x.size(); ++i) { const float v = b2.process (b.process (a2.process (a.process (x[i])))); if (i >= from) acc += (double) v * v; }
    return 10.0 * std::log10 (juce::jmax (1.0e-20, acc / (double) (x.size() - from)));
}
bool allFinite (const std::vector<float>& x, float limit = 3.9f)
{
    for (float v : x) if (! std::isfinite (v) || std::abs (v) > limit) return false;
    return true;
}

/** Plays `in` through the engine with fixed settings (after the cab IR has arrived). */
std::vector<float> render (Engine& e, const std::vector<float>& in, const Settings& s, int block = 256)
{
    e.reset();
    std::vector<float> out (in);
    for (size_t i = 0; i < out.size(); i += (size_t) block) e.process (out.data() + i, (int) juce::jmin ((size_t) block, out.size() - i), s);
    return out;
}
void waitForCab (Engine& e, int block)
{
    std::vector<float> z ((size_t) block, 0.f); Settings s;
    for (int i = 0; i < 200 && ! e.cabReady(); ++i) { e.process (z.data(), block, s); juce::Thread::sleep (10); }
}
Settings at (int cap, int hl, int vo) { Settings s; s.capture = cap; s.highlow = hl; s.voice = vo; return s; }
juce::String settingName (int cap, int hl, int vo)
{
    static const char* roman[5] = { "I", "II", "III", "IV", "V" };
    return juce::String (roman[cap]) + (hl ? " LOW" : " HIGH") + (vo ? " LOWER" : " UPPER");
}

void writeWav (const juce::File& f, const std::vector<float>& x, double sr)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
    if (os == nullptr) return;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), sr, 1, 24, {}, 0));
    if (w == nullptr) return;
    os.release();
    const float* ch[1] = { x.data() };
    w->writeFromFloatArrays (ch, 1, (int) x.size());
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::File outDir (argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]) : juce::File::getCurrentWorkingDirectory());
    outDir.createDirectory();
    const bool measure = argc > 2 && juce::String (argv[2]) == "--measure";
    constexpr double SR = 48000.0; constexpr int BLOCK = 256;
    const auto di = guitar (SR, 4.0);
    const size_t from = (size_t) (SR * 0.5);

    Engine e;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    const auto err = e.prepare (SR, BLOCK);
    log ("OBSIDIAN test  (captures loaded in " + juce::String ((juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0, 2) + " s)");
    check (e.loadedCaptures() == kCaptures && err.isEmpty(), "all 9 captures load from inside the plugin" + (err.isEmpty() ? juce::String() : ": " + err));
    waitForCab (e, BLOCK);
    check (e.cabReady(), "the 4x12 cab IR loads");

    // ---------------------------------------------------------------- how far down the input must go to clean up (GAIN range)
    if (argc > 2 && juce::String (argv[2]) == "--gainprobe")
    {
        std::vector<float> note ((size_t) (SR * 3.0), 0.f);
        {
            const int len = (int) (SR / 82.41); std::vector<float> line ((size_t) len); uint32_t sd = 4242u;
            for (auto& v : line) { sd = sd * 1664525u + 1013904223u; v = ((float) (sd >> 9) * (1.f / 8388608.f) * 2.f - 1.f) * 0.45f; }
            for (size_t i = 0, pos = 0; i < note.size(); ++i) { const size_t nx = (pos + 1) % (size_t) len; const float y = line[pos]; line[pos] = 0.992f * 0.5f * (y + line[nx]); pos = nx; note[i] = y; }
        }
        for (int c = 0; c < 5; ++c)
        {
            juce::String l = settingName (c, 1, 0) + ":";
            for (float db : { 0.f, -12.f, -24.f, -36.f, -48.f })
            {
                std::vector<float> in (note); for (auto& v : in) v *= obs::dsp::dbToGain (db);
                const auto y = render (e, in, at (c, 1, 0));
                const double f = rmsDb (y, (size_t) (SR * 0.05), (size_t) (SR * 0.55)) - rmsDb (y, (size_t) (SR * 2.3), (size_t) (SR * 2.8));
                l << "  in " << (int) db << " dB: level " << juce::String (loudDb (y, (size_t) (SR * 0.05)), 1) << ", fades " << juce::String (f, 1) << " |";
            }
            std::cout << l << std::endl;
        }
        std::cout << "(the dry note itself fades " << juce::String (rmsDb (note, (size_t) (SR * 0.05), (size_t) (SR * 0.55)) - rmsDb (note, (size_t) (SR * 2.3), (size_t) (SR * 2.8)), 1) << " dB)" << std::endl;
        return 0;
    }

    // ---------------------------------------------------------------- the level-match table
    if (measure)
    {
        e.useLevelMatch = false;
        juce::String line = "const float Engine::kMatchDb[kSettings] = {\n   ";
        for (int c = 0; c < 5; ++c)
        {
            for (int hl = 0; hl < 2; ++hl) for (int vo = 0; vo < 2; ++vo)
            {
                const auto y = render (e, di, at (c, hl, vo));
                line << " " << juce::String (-18.0 - loudDb (y, from), 2) << "f,";
            }
            line << (c < 4 ? "  " : "");
        }
        std::cout << line.dropLastCharacters (1) << " };" << std::endl;
        // CAB off: the raw amp, as loud as through the cab (on every amp-only setting, averaged)
        double d = 0; int k = 0;
        for (int c = 0; c < 3; ++c) for (int hl = 0; hl < 2; ++hl)
        {
            Settings on = at (c, hl, 0), off = on; off.cab = false;
            d += loudDb (render (e, di, on), from) - loudDb (render (e, di, off), from); ++k;
        }
        std::cout << "const float Engine::kRawTrimDb = " << juce::String (d / k + (double) Engine::kRawTrimDb, 2) << "f;" << std::endl;
        return 0;
    }

    // ---------------------------------------------------------------- the 20 settings
    log ("\nThe switches (CAPTURE x HIGH/LOW x VOICE):");
    static const char* expectFile[20] = {
        "Head with Blower Box", "Head with Plumes M2", "Head - tonecast", "Head - tonecast",
        "EL34", "EL34", "EL34", "EL34",
        "6L6-EL34 combo", "6L6-EL34 combo", "6L6-EL34 combo", "6L6-EL34 combo",
        "KT66 412 rig with Nephilim Tight", "KT66 412 rig with Nephilim Beefy", "KT66 412 rig - tonecast", "KT66 412 rig - tonecast",
        "Rig - hiagogtr", "Rig - hiagogtr", "Rig - hiagogtr", "Rig - hiagogtr" };
    std::vector<std::vector<float>> outs;
    std::vector<double> levels;
    bool finite = true;
    for (int c = 0; c < 5; ++c) for (int hl = 0; hl < 2; ++hl) for (int vo = 0; vo < 2; ++vo)
    {
        const auto r = route (c, hl, vo);
        const juce::String file = captureInfo (r.cap).file;
        const int idx = c * 4 + hl * 2 + vo;
        auto y = render (e, di, at (c, hl, vo));
        finite &= allFinite (y);
        levels.push_back (loudDb (y, from));
        const juce::String what = settingName (c, hl, vo).paddedRight (' ', 16) + " -> " + file
            + (r.boost >= 0 ? juce::String (" + modelled ") + (r.boost % 2 ? "LOWER" : "UPPER") + " boost" : juce::String())
            + (r.lowVoice ? " + low-mid voicing" : "") + (captureInfo (r.cap).rig ? "  (full rig)" : "  (amp + 4x12 cab)")
            + "  " + juce::String (levels.back(), 1) + " dB";
        check (file.startsWith (expectFile[idx]) && loudDb (y, from) > -40.0, what);
        outs.push_back (std::move (y));
    }
    check (finite, "no NaN or blow-ups in any setting");

    // every setting sounds different from every other (no switch is dead)
    double closest = 1.0e9; juce::String closestPair;
    for (int a = 0; a < 20; ++a) for (int b = a + 1; b < 20; ++b)
    {
        double num = 0, den = 0;
        for (size_t i = from; i < outs[(size_t) a].size(); ++i)
        {
            const double d = outs[(size_t) a][i] - outs[(size_t) b][i];
            num += d * d; den += (double) outs[(size_t) a][i] * outs[(size_t) a][i];
        }
        const double diffDb = 10.0 * std::log10 (num / juce::jmax (1.0e-20, den));
        if (diffDb < closest) { closest = diffDb; closestPair = settingName (a / 4, (a / 2) % 2, a % 2) + " / " + settingName (b / 4, (b / 2) % 2, b % 2); }
    }
    check (closest > -20.0, "all 20 settings sound different (closest pair " + closestPair + ": difference " + juce::String (closest, 1) + " dB)");

    double lo = 1e9, hi = -1e9; for (double l : levels) { lo = juce::jmin (lo, l); hi = juce::jmax (hi, l); }
    check (hi - lo < 1.0, "level matched (K-weighted, like LUFS): all 20 settings within " + juce::String (hi - lo, 2) + " dB (" + juce::String (lo, 1) + " .. " + juce::String (hi, 1) + " dB)");

    // ---------------------------------------------------------------- knobs
    log ("\nThe knobs (each at 0 and at 10, on I HIGH UPPER):");
    auto knob = [&] (float Settings::* k, float v) { Settings s = at (0, 0, 0); s.*k = v; return render (e, di, s); };
    {
        // more gain = more saturation: a single note sustains longer (takes longer to fall 20 dB below its peak)
        std::vector<float> note ((size_t) (SR * 3.0), 0.f);
        {
            const int len = (int) (SR / 82.41); std::vector<float> line ((size_t) len); uint32_t sd = 4242u;
            for (auto& v : line) { sd = sd * 1664525u + 1013904223u; v = ((float) (sd >> 9) * (1.f / 8388608.f) * 2.f - 1.f) * 0.45f; }
            for (size_t i = 0, pos = 0; i < note.size(); ++i) { const size_t nx = (pos + 1) % (size_t) len; const float y = line[pos]; line[pos] = 0.992f * 0.5f * (y + line[nx]); pos = nx; note[i] = y; }
        }
        auto fade = [&] (float g) {          // how far the note falls from its first half second to 2 s later
            Settings s = at (0, 1, 0); s.gain = g; const auto y = render (e, note, s);
            return rmsDb (y, (size_t) (SR * 0.05), (size_t) (SR * 0.55)) - rmsDb (y, (size_t) (SR * 2.3), (size_t) (SR * 2.8)); };
        const double f0 = fade (0.f), f25 = fade (2.5f), f5 = fade (5.f), f10 = fade (10.f);
        check (f0 > f25 + 2.0 && f25 > f5 + 0.5 && f10 <= f5 + 0.3, "GAIN goes from clean-ish to saturated: a note fades " + juce::String (f0, 1) + " dB (0) -> " + juce::String (f25, 1) + " (2.5) -> " + juce::String (f5, 1) + " (5) -> " + juce::String (f10, 1) + " dB (10) over 2 s, on I LOW");
    }
    struct Band { const char* name; float Settings::* k; float lo, hi; double minDelta; };
    const Band bands[] = { { "BASS", &Settings::bass, 60.f, 160.f, 6.0 }, { "MID", &Settings::mid, 450.f, 900.f, 6.0 },
                           { "TREBLE", &Settings::treble, 3500.f, 7000.f, 6.0 }, { "DETAIL", &Settings::detail, 6000.f, 12000.f, 5.0 },
                           { "DEPTH", &Settings::depth, 70.f, 110.f, 5.0 } };
    for (auto& b : bands)
    {
        const double d0 = bandDb (knob (b.k, 0.f), SR, b.lo, b.hi, from), d10 = bandDb (knob (b.k, 10.f), SR, b.lo, b.hi, from);
        check (d10 - d0 > b.minDelta, juce::String (b.name) + " moves " + juce::String ((int) b.lo) + "-" + juce::String ((int) b.hi) + " Hz by " + juce::String (d10 - d0, 1) + " dB");
    }
    {
        const double base = rmsDb (knob (&Settings::level, 5.f), from);
        const double l0 = rmsDb (knob (&Settings::level, 0.f), from) - base, l10 = rmsDb (knob (&Settings::level, 10.f), from) - base;
        const double m0 = rmsDb (knob (&Settings::master, 0.f), from) - base, m10 = rmsDb (knob (&Settings::master, 10.f), from) - base;
        check (std::abs (l0 + 12) < 0.5 && std::abs (l10 - 12) < 0.5, "LEVEL: " + juce::String (l0, 1) + " / +" + juce::String (l10, 1) + " dB");
        check (std::abs (m0 + 15) < 0.5 && std::abs (m10 - 15) < 0.5, "MASTER: " + juce::String (m0, 1) + " / +" + juce::String (m10, 1) + " dB");
    }

    // ---------------------------------------------------------------- POWER and CAB
    log ("\nPOWER and CAB:");
    {
        Settings s = at (0, 0, 0); s.power = false;
        const auto y = render (e, di, s);
        double diff = 0; for (size_t i = from; i < y.size(); ++i) diff = juce::jmax (diff, (double) std::abs (y[i] - di[i - (size_t) e.latency()]));
        check (diff < 1.0e-5, "POWER off passes your dry guitar straight through");
        // off -> on while playing: the amp comes back, smoothly
        e.reset(); std::vector<float> y2 (di);
        for (size_t i = 0; i < y2.size(); i += BLOCK)
        {
            Settings t = at (0, 0, 0); t.power = i < (size_t) SR * 1 || i >= (size_t) SR * 2;   // on, off at 1 s, on again at 2 s
            e.process (y2.data() + i, (int) juce::jmin ((size_t) BLOCK, y2.size() - i), t);
        }
        const double onLvl = rmsDb (y2, (size_t) (SR * 0.5), (size_t) (SR * 1.0)), backLvl = rmsDb (y2, (size_t) (SR * 2.5), (size_t) (SR * 3.5));
        check (allFinite (y2) && std::abs (onLvl - backLvl) < 3.0, "POWER on again: the amp is back (" + juce::String (onLvl, 1) + " / " + juce::String (backLvl, 1) + " dB)");
    }
    {
        Settings on = at (0, 1, 0), off = on; off.cab = false;
        const auto a = render (e, di, on), b = render (e, di, off);
        const double fizzOn = bandDb (a, SR, 7000.f, 15000.f, from) - rmsDb (a, from), fizzOff = bandDb (b, SR, 7000.f, 15000.f, from) - rmsDb (b, from);
        check (fizzOff > fizzOn + 10.0, "CAB off on an amp-only capture: raw amp out (fizz above 7 kHz " + juce::String (fizzOn, 1) + " -> " + juce::String (fizzOff, 1) + " dB)");
        Settings ron = at (3, 1, 0), roff = ron; roff.cab = false;
        const auto c = render (e, di, ron), d = render (e, di, roff);
        double md = 0; for (size_t i = 0; i < c.size(); ++i) md = juce::jmax (md, (double) std::abs (c[i] - d[i]));
        check (md < 1.0e-6, "CAB leaves the full-rig captures (IV, V) alone (their cab is in the capture)");
    }

    // ---------------------------------------------------------------- switching while playing
    log ("\nSwitching while playing:");
    {
        // the reference: how steep the signal gets on its own, playing one setting
        auto steep = [] (const std::vector<float>& y, size_t a, size_t b) { float m = 0; for (size_t i = juce::jmax ((size_t) 1, a); i < b && i < y.size(); ++i) m = juce::jmax (m, std::abs (y[i] - y[i - 1])); return m; };
        float ref = 0;
        for (int k = 0; k < 20; ++k) ref = juce::jmax (ref, steep (outs[(size_t) k], from, outs[(size_t) k].size()));
        for (int c = 0; c < 3; ++c) for (int hl = 0; hl < 2; ++hl) for (int vo = 0; vo < 2; ++vo)   // the raw amp (CAB off) is steeper by nature
        { Settings t = at (c, hl, vo); t.cab = false; const auto y = render (e, di, t); ref = juce::jmax (ref, steep (y, from, y.size())); }
        e.reset();
        const auto longDi = guitar (SR, 12.0, 777u);
        std::vector<float> y (longDi);
        juce::Random rng (5); Settings s = at (0, 0, 0); float worst = 0; int flips = 0;
        std::vector<size_t> flipsAt;
        for (size_t i = 0; i < y.size(); i += BLOCK)
        {
            if (i > 0 && i % (size_t) (SR * 0.3) < (size_t) BLOCK)
            {
                switch (rng.nextInt (4))
                {
                    case 0: s.capture = (s.capture + 1 + rng.nextInt (4)) % 5; break;
                    case 1: s.highlow ^= 1; break;
                    case 2: s.voice ^= 1; break;
                    default: s.cab = ! s.cab; break;
                }
                ++flips; flipsAt.push_back (i);
            }
            e.process (y.data() + i, (int) juce::jmin ((size_t) BLOCK, y.size() - i), s);
        }
        for (auto f : flipsAt) worst = juce::jmax (worst, steep (y, f, f + (size_t) (SR * 0.05)));
        check (allFinite (y) && worst < ref * 1.25f, juce::String (flips) + " switch flips while playing, no clicks (steepest step " + juce::String (worst, 3) + ", playing alone " + juce::String (ref, 3) + ")");
    }

    // ---------------------------------------------------------------- other rates and block sizes
    log ("\nOther sample rates and block sizes:");
    for (double rate : { 44100.0, 88200.0, 96000.0 })
    {
        Engine e2; const auto er = e2.prepare (rate, 512); waitForCab (e2, 512);
        const auto in = guitar (rate, 4.0);
        bool ok = er.isEmpty() && e2.cabReady(); double worst = 0;
        for (int c = 0; c < 5; ++c) for (int hl = 0; hl < 2; ++hl)
        {
            const auto y = render (e2, in, at (c, hl, 0), 512);
            ok &= allFinite (y);
            worst = juce::jmax (worst, std::abs (loudDb (y, (size_t) (rate * 0.5), rate) - levels[(size_t) (c * 4 + hl * 2)]));
        }
        check (ok && worst < 1.0, juce::String (rate / 1000.0, 1) + " kHz: all captures play, as loud as at 48 kHz (within " + juce::String (worst, 2) + " dB), latency " + juce::String (e2.latency()) + " samples");
    }
    for (int bs : { 1, 17, 64, 2048 })
    {
        const auto y = render (e, di, at (2, 0, 1), bs);
        const auto ref = render (e, di, at (2, 0, 1), BLOCK);
        double md = 0; for (size_t i = 0; i < y.size(); ++i) md = juce::jmax (md, (double) std::abs (y[i] - ref[i]));
        check (allFinite (y) && md < 2.0e-3, "block size " + juce::String (bs) + ": same sound (max difference " + juce::String (md, 6) + ")");
    }

    // ---------------------------------------------------------------- the plugin: state, host parameters
    log ("\nThe plugin:");
    {
        ObsidianProcessor p; p.setPlayConfigDetails (2, 2, SR, BLOCK); p.prepareToPlay (SR, BLOCK);
        check (p.loadProblem.isEmpty(), "the plugin loads its captures");
        const char* names[] = { "gain", "bass", "mid", "treble", "level", "master", "depth", "detail", "capture", "highlow", "voice", "power", "cab" };
        const float vals[] = { 7.5f, 3.f, 6.5f, 4.f, 6.f, 3.5f, 8.f, 2.f, 3.f, 1.f, 1.f, 0.f, 0.f };
        for (int i = 0; i < 13; ++i) p.setParamFromUi (names[i], vals[i]);
        const auto s = p.readSettings();
        check (s.gain == 7.5f && s.capture == 3 && s.highlow == 1 && s.voice == 1 && ! s.power && ! s.cab, "every control reaches the engine (as the DAW sees it)");
        juce::MemoryBlock mb; p.getStateInformation (mb);
        ObsidianProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
        bool same = true;
        for (int i = 0; i < 13; ++i) same &= std::abs (q.apvts.getRawParameterValue (names[i])->load() - vals[i]) < 1.0e-4f;
        check (same && q.stateGen.load() == 1, "saved state comes back exactly (a DAW project reopens as you left it)");
        // stereo in, the guitar on input 1: stereo out, both sides the same
        juce::AudioBuffer<float> buf (2, BLOCK); juce::MidiBuffer midi;
        p.setParamFromUi ("power", 1.f);
        bool both = true;
        for (int k = 0; k < 40; ++k)
        {
            for (int i = 0; i < BLOCK; ++i) { buf.setSample (0, i, di[(size_t) (k * BLOCK + i)]); buf.setSample (1, i, 0.f); }
            p.processBlock (buf, midi);
            for (int i = 0; i < BLOCK; ++i) both &= buf.getSample (0, i) == buf.getSample (1, i);
        }
        check (both && buf.getMagnitude (0, 0, BLOCK) > 1.0e-4f, "guitar on input 1 comes out on both sides");
    }

    // ---------------------------------------------------------------- demo
    {
        std::vector<float> all;
        juce::String idx;
        const auto riff = guitar (SR, 4.0, 99u);
        for (int c = 0; c < 5; ++c) for (int hl = 0; hl < 2; ++hl) for (int vo = 0; vo < 2; ++vo)
        {
            if (hl == 1 && vo == 1) continue;      // (LOW LOWER is LOW with the voicing EQ: left out to keep it short)
            idx << juce::String (all.size() / SR, 1) << " s  " << settingName (c, hl, vo) << "\n";
            const auto y = render (e, riff, at (c, hl, vo));
            all.insert (all.end(), y.begin(), y.end());
            all.insert (all.end(), (size_t) (SR * 0.4), 0.f);
        }
        writeWav (outDir.getChildFile ("OBSIDIAN demo - 15 settings.wav"), all, SR);
        outDir.getChildFile ("OBSIDIAN demo - 15 settings.txt").replaceWithText (idx);
    }

    log ("\n" + juce::String (failures == 0 ? "ALL PASSED" : juce::String (failures) + " FAILED"));
    outDir.getChildFile ("report.txt").replaceWithText (report.joinIntoString ("\n") + "\n");
    return failures == 0 ? 0 : 1;
}
