/*  Obsidian Synth · the offline test (no window). Plays the whole instrument (engine + output stage) and fails (exit code 1)
    on NaN / Inf, clipping, clicks, stuck or runaway voices, silence, or being too slow:
      1. a note, a chord (levels, release to silence)        6. fuzz: random settings every few ms, random notes, random
      2. polyphony: 16 notes, 40 fast notes (stealing)          block sizes, five sample rates
      3. clicks: stealing, retriggering, switches re-making   7. extremes: full resonance + drive, fast filter sweeps
         voices, all on a pure sine (no step may exceed       8. the state saved and loaded back
         what the sine itself can do)                         9. speed: 16 notes of 14 detuned saws, vowel filter, LFO
      4. MONO / LEGATO note stack, glide, sustain pedal      10. alias check of the oscillators (a high saw)
      5. every preset (presets.json): their levels
    and writes WAVs to listen to.
      SynthTest [outFolder] [presets.json]                                                                             */
#include "../PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdio>
#include <complex>

using namespace obs;

static int failures = 0;
static void fail (const juce::String& s) { ++failures; std::printf ("  FAIL  %s\n", s.toRawUTF8()); }
static double db (double x) { return 20 * std::log10 (std::max (1e-12, x)); }

struct Ev { int at; int type; int a; float b; };          // type: 0 on, 1 off, 2 cc, 3 bend (a = -8192..8191)
struct Render { juce::AudioBuffer<float> buf; double rms = 0, peak = 0, maxStep = 0; bool bad = false; double secs = 0; };

static void setP (SynthProcessor& p, const char* id, float v)
{
    if (auto* q = p.apvts.getParameter (id)) q->setValueNotifyingHost (q->convertTo0to1 (v));
    else fail (juce::String ("no parameter ") + id);
}
static void resetAll (SynthProcessor& p)
{
    for (int i = 0; i < P_COUNT; ++i) if (auto* q = p.apvts.getParameter (paramDefs()[i].id)) q->setValueNotifyingHost (q->getDefaultValue());
}
/** a pure sine: one oscillator, no sub, no noise, no filter, no drive colour to speak of (for the click tests) */
static void sinePatch (SynthProcessor& p)
{
    resetAll (p);
    setP (p, "syn.a.wave", 3); setP (p, "syn.a.voices", 1); setP (p, "syn.a.shape", 0); setP (p, "syn.b.on", 0); setP (p, "syn.sn.on", 0);
    setP (p, "syn.flt.on", 0); setP (p, "syn.flt.drive", 0); setP (p, "syn.lfo.on", 0); setP (p, "syn.fx.width", 100);
}
static Render render (SynthProcessor& p, double seconds, const std::vector<Ev>& evs, double sr = 48000, int block = 512,
                      std::function<void (int64_t)> perBlock = {}, double measureFrom = 0, double measureTo = 1e9, juce::Random* rndBlocks = nullptr)
{
    Render r; const int total = (int) (seconds * sr);
    r.buf.setSize (2, total); r.buf.clear();
    juce::AudioBuffer<float> b (2, 8192); juce::MidiBuffer mb;
    double acc = 0; int64_t n = 0; float prev[2] {};
    size_t ei = 0;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    for (int off = 0; off < total;)
    {
        const int len = std::min (rndBlocks ? 1 + rndBlocks->nextInt (2048) : block, total - off);
        b.setSize (2, len, false, false, true); mb.clear();
        while (ei < evs.size() && evs[ei].at < off + len)
        {
            const auto& e = evs[ei]; const int pos = std::max (0, e.at - off);
            if (e.type == 0) mb.addEvent (juce::MidiMessage::noteOn (1, e.a, e.b), pos);
            else if (e.type == 1) mb.addEvent (juce::MidiMessage::noteOff (1, e.a), pos);
            else if (e.type == 2) mb.addEvent (juce::MidiMessage::controllerEvent (1, e.a, (int) e.b), pos);
            else mb.addEvent (juce::MidiMessage::pitchWheel (1, e.a + 8192), pos);
            ++ei;
        }
        if (perBlock) perBlock (off);
        p.processBlock (b, mb);
        for (int c = 0; c < 2; ++c)
        {
            const float* x = b.getReadPointer (c);
            for (int s = 0; s < len; ++s)
            {
                if (! std::isfinite (x[s])) { r.bad = true; continue; }
                r.peak = std::max (r.peak, (double) std::abs (x[s]));
                r.maxStep = std::max (r.maxStep, (double) std::abs (x[s] - prev[c])); prev[c] = x[s];
                const double t = (off + s) / sr;
                if (t >= measureFrom && t < measureTo) { acc += (double) x[s] * x[s]; ++n; }
            }
            r.buf.copyFrom (c, off, x, len);
        }
        off += len;
    }
    r.secs = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
    r.rms = n ? std::sqrt (acc / n / 2) : 0;
    return r;
}
static void writeWav (const juce::File& f, const juce::AudioBuffer<float>& b, double sr = 48000)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    if (auto os = std::unique_ptr<juce::OutputStream> (f.createOutputStream().release()))
        if (auto* w = wav.createWriterFor (os.get(), sr, 2, 24, {}, 0)) { os.release(); std::unique_ptr<juce::AudioFormatWriter> ww (w); ww->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
}
static bool check (const juce::String& what, const Render& r, double minDb = -45, double maxPeak = 1.0)
{
    const bool ok = ! r.bad && r.peak <= maxPeak && db (r.rms) > minDb;
    std::printf ("  %-40s rms %6.1f dB  peak %5.2f  %s\n", what.toRawUTF8(), db (r.rms), r.peak, ok ? "ok" : "");
    if (r.bad) fail (what + ": NaN / Inf");
    if (r.peak > maxPeak) fail (what + ": peak " + juce::String (r.peak, 3));
    if (db (r.rms) <= minDb) fail (what + ": too quiet (" + juce::String (db (r.rms), 1) + " dB)");
    return ok;
}
static double rmsOf (const juce::AudioBuffer<float>& b, double from, double to, double sr = 48000)
{
    double acc = 0; int64_t n = 0;
    for (int c = 0; c < 2; ++c) for (int s = (int) (from * sr); s < std::min (b.getNumSamples(), (int) (to * sr)); ++s) { acc += (double) b.getSample (c, s) * b.getSample (c, s); ++n; }
    return n ? std::sqrt (acc / n) : 0;
}
static std::vector<Ev> chord (std::initializer_list<int> notes, double on, double off, double sr = 48000, float vel = .8f)
{
    std::vector<Ev> e;
    for (int n : notes) e.push_back ({ (int) (on * sr), 0, n, vel });
    for (int n : notes) e.push_back ({ (int) (off * sr), 1, n, 0 });
    std::sort (e.begin(), e.end(), [] (const Ev& a, const Ev& b) { return a.at < b.at; });
    return e;
}

/* --levels presets.json out.json: each preset's loudness on the engine itself (before the output stage), with its trim
   at 0: the loudest 400 ms of a held C4 and of a held C3-E3-G3 triad, averaged in dB. tools/level_presets.py turns
   them into siren_trim.js. */
static int runLevels (const juce::File& in, const juce::File& outFile)
{
    const double SR = 48000; Engine e; e.prepare (SR);
    auto j = juce::JSON::parse (in);
    auto* list = j["presets"].getArray(); if (list == nullptr) { std::printf ("no presets in %s\n", in.getFullPathName().toRawUTF8()); return 1; }
    juce::DynamicObject::Ptr res (new juce::DynamicObject());
    for (auto& pr : *list)
    {
        Snapshot S; for (int i = 0; i < P_COUNT; ++i) S.v[(size_t) i] = (float) paramDefs()[i].def;
        if (auto* o = pr["v"].getDynamicObject()) for (auto& kv : o->getProperties()) { const int i = paramIndex (kv.name.toString()); if (i >= 0) S.v[(size_t) i] = (float) (double) kv.value; }
        S.v[P_trim] = 0; S.v[P_level] = 0;
        double sum = 0;
        for (int take = 0; take < 2; ++take)
        {
            e.reset();
            if (take == 0) e.noteOn (60, .8f, S); else { e.noteOn (48, .8f, S); e.noteOn (52, .8f, S); e.noteOn (55, .8f, S); }
            const int total = (int) (SR * 3), win = (int) (SR * .4);
            std::vector<double> sq ((size_t) total);
            float L[512], R[512];
            for (int off = 0; off < total; off += 512)
            {
                const int len = std::min (512, total - off);
                std::fill (L, L + len, 0.f); std::fill (R, R + len, 0.f);
                e.render (S, L, R, len);
                for (int s = 0; s < len; ++s) { const double m = (L[s] + R[s]) * .5; sq[(size_t) (off + s)] = m * m; }
            }
            double acc = 0, best = 0;
            for (int s = 0; s < total; ++s) { acc += sq[(size_t) s]; if (s >= win) acc -= sq[(size_t) (s - win)]; if (s >= win - 1) best = std::max (best, acc / win); }
            sum += db (std::sqrt (best));
        }
        res->setProperty (pr["name"].toString(), sum / 2);
    }
    outFile.replaceWithText (juce::JSON::toString (juce::var (res.get())));
    std::printf ("%d presets measured\n", list->size());
    return 0;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc > 3 && juce::String (argv[1]) == "--levels")
        return runLevels (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]), juce::File::getCurrentWorkingDirectory().getChildFile (argv[3]));
    const juce::File out (argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]) : juce::File::getCurrentWorkingDirectory().getChildFile ("test-out"));
    out.createDirectory();
    const double SR = 48000;
    SynthProcessor p;
    p.setPlayConfigDetails (0, 2, SR, 512);
    p.prepareToPlay (SR, 512);

    std::printf ("1. a note, a chord\n");
    {
        resetAll (p); p.reset();
        auto r = render (p, 3, chord ({ 60 }, .1, 1.6), SR, 512, {}, .3, 1.5);
        check ("C4, default sound", r, -40);
        writeWav (out.getChildFile ("01-default-note.wav"), r.buf);
        const double tail = rmsOf (r.buf, 2.6, 3);
        std::printf ("  %-40s %6.1f dB\n", "1 s after the release", db (tail));
        if (db (tail) > -90) fail ("the note doesn't die away");
        if (p.engineForTests().activeVoices() != 0) fail ("a voice is still playing after the release");
        p.reset();
        auto c = render (p, 3, chord ({ 48, 55, 60, 64, 67 }, .1, 2), SR, 512, {}, .3, 1.9);
        check ("a five-note chord", c, -40);
        writeWav (out.getChildFile ("02-chord.wav"), c.buf);
    }

    std::printf ("2. polyphony and stealing\n");
    {
        resetAll (p); p.reset(); setP (p, "syn.poly", 16);
        std::vector<Ev> e; for (int i = 0; i < 16; ++i) { e.push_back ({ (int) (SR * (.1 + i * .01)), 0, 40 + i * 3, .8f }); }
        for (int i = 0; i < 16; ++i) e.push_back ({ (int) (SR * 2), 1, 40 + i * 3, 0 });
        std::sort (e.begin(), e.end(), [] (const Ev& a, const Ev& b) { return a.at < b.at; });
        int most = 0;
        auto r = render (p, 3.5, e, SR, 512, [&] (int64_t) { most = std::max (most, p.engineForTests().activeVoices()); }, .5, 1.9);
        check ("16 notes at once", r, -40);
        std::printf ("  %-40s %d\n", "most voices at once", most);
        if (most != 16) fail ("expected 16 voices, had " + juce::String (most));
        writeWav (out.getChildFile ("03-sixteen.wav"), r.buf);
        // 40 notes, 30 ms apart, each held 1 s, VOICES = 6: stealing all the time
        p.reset(); setP (p, "syn.poly", 6);
        const int stolen0 = p.engineForTests().voicesStolen();
        std::vector<Ev> f; for (int i = 0; i < 40; ++i) { f.push_back ({ (int) (SR * (.1 + i * .03)), 0, 48 + (i * 7) % 24, .9f }); f.push_back ({ (int) (SR * (1.1 + i * .03)), 1, 48 + (i * 7) % 24, 0 }); }
        std::sort (f.begin(), f.end(), [] (const Ev& a, const Ev& b) { return a.at < b.at; });
        most = 0;
        auto s = render (p, 4, f, SR, 256, [&] (int64_t) { most = std::max (most, p.engineForTests().activeVoices()); }, .2, 2);
        check ("40 fast notes, 6 voices", s, -40);
        std::printf ("  %-40s %d (stolen %d)\n", "most voices at once", most, p.engineForTests().voicesStolen() - stolen0);
        if (most > 6) fail ("VOICES = 6 but " + juce::String (most) + " played");
        if (p.engineForTests().voicesStolen() - stolen0 < 20) fail ("expected the voices to be stolen");
    }

    std::printf ("3. clicks (on a pure sine: no step may be bigger than the sines can make)\n");
    {
        auto clickCheck = [&] (const juce::String& what, const Render& r, int maxVoices, int topNote)
        {
            // the steepest a sine of amplitude A at f can move in one sample is A 2 pi f / sr; the voices' peak is .9 x the
            // output gain .5, through the compressor's makeup (~1.6): a generous bound per voice, times the voices
            const double f = 440.0 * std::pow (2.0, (topNote - 69) / 12.0);
            const double bound = maxVoices * .9 * .5 * 1.7 * kTau * f / SR * 1.25 + 1e-4;
            const bool ok = r.maxStep <= bound && ! r.bad;
            std::printf ("  %-40s step %.4f (bound %.4f)  %s\n", what.toRawUTF8(), r.maxStep, bound, ok ? "ok" : "");
            if (! ok) fail (what + ": a click (step " + juce::String (r.maxStep, 4) + " > " + juce::String (bound, 4) + ")");
        };
        sinePatch (p); p.reset(); setP (p, "syn.poly", 2); setP (p, "syn.env.a.att", 1); setP (p, "syn.env.a.rel", 5);
        std::vector<Ev> e; for (int i = 0; i < 12; ++i) { e.push_back ({ (int) (SR * (.05 + i * .05)), 0, 60 + (i % 5), 1.f }); }
        e.push_back ({ (int) (SR * 1), 2, 123, 0 });
        auto r = render (p, 1.4, e, SR, 128);
        clickCheck ("stealing every 50 ms (2 voices)", r, 2, 64);
        writeWav (out.getChildFile ("04-steal-sine.wav"), r.buf);
        // the same key again and again (retrigger from where it is), with a long release
        sinePatch (p); p.reset(); setP (p, "syn.env.a.rel", 800);
        std::vector<Ev> g; for (int i = 0; i < 10; ++i) { g.push_back ({ (int) (SR * (.05 + i * .08)), 0, 62, i % 2 ? .3f : 1.f }); g.push_back ({ (int) (SR * (.09 + i * .08)), 1, 62, 0 }); }
        auto r2 = render (p, 1.5, g, SR, 64);
        clickCheck ("one key retriggered 10 times", r2, 1, 62);
        // switches that re-make the voices while a chord plays (crossfaded)
        sinePatch (p); p.reset();
        int k = 0;
        auto r3 = render (p, 2.5, chord ({ 60, 64, 67 }, .05, 2.2), SR, 256, [&] (int64_t off)
        {
            if (off > SR * .3 && (++k % 40) == 0) { setP (p, "syn.char", (float) ((k / 40) % 2 ? 1 : 0)); setP (p, "syn.lfo.on", (float) ((k / 40) % 2)); }
        });
        clickCheck ("switches flipped under a chord", r3, 4, 67);
        // MONO: a legato run and a note-stack return
        sinePatch (p); p.reset(); setP (p, "syn.vmode", 2); setP (p, "syn.glide", 60);
        std::vector<Ev> m { { 2400, 0, 60, .9f }, { 12000, 0, 64, .9f }, { 21600, 0, 67, .9f }, { 31200, 1, 67, 0 }, { 40800, 1, 64, 0 }, { 50400, 1, 60, 0 } };
        auto r4 = render (p, 2, m, SR, 512);
        clickCheck ("LEGATO run and back down the stack", r4, 1, 67);
    }

    std::printf ("4. MONO / LEGATO, glide, sustain pedal\n");
    {
        resetAll (p); p.reset(); setP (p, "syn.vmode", 1);
        int most = 0;
        std::vector<Ev> e { { 4800, 0, 60, .8f }, { 9600, 0, 64, .8f }, { 14400, 0, 67, .8f }, { 48000, 1, 67, 0 }, { 52800, 1, 64, 0 }, { 57600, 1, 60, 0 } };
        render (p, 2.5, e, SR, 512, [&] (int64_t) { most = std::max (most, p.engineForTests().activeVoices()); });
        std::printf ("  %-40s %d\n", "MONO: most voices at once", most);
        if (most != 1) fail ("MONO played " + juce::String (most) + " voices");
        if (p.engineForTests().activeVoices() != 0) fail ("MONO: a voice is left after all keys were let go");
        // sustain pedal: notes let go while it is down keep ringing, then stop when it comes up
        resetAll (p); p.reset(); setP (p, "syn.env.a.sus", 100); setP (p, "syn.env.a.rel", 50);
        std::vector<Ev> s { { 2400, 2, 64, 127 }, { 4800, 0, 60, .8f }, { 4800, 0, 64, .8f }, { 14400, 1, 60, 0 }, { 14400, 1, 64, 0 }, { 72000, 2, 64, 0 } };
        int during = 0;
        auto r = render (p, 2.5, s, SR, 512, [&] (int64_t off) { if (off > 48000 && off < 60000) during = std::max (during, p.engineForTests().activeVoices()); });
        std::printf ("  %-40s %d voices (after the keys were let go)\n", "pedal down", during);
        if (during != 2) fail ("the pedal didn't hold the notes");
        if (p.engineForTests().activeVoices() != 0) fail ("the notes didn't stop when the pedal came up");
        if (db (rmsOf (r.buf, 2.2, 2.5)) > -90) fail ("sound after the pedal came up");
    }

    std::printf ("5. presets\n");
    {
        juce::File pf (argc > 2 ? juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]) : juce::File());
        auto j = pf.existsAsFile() ? juce::JSON::parse (pf) : juce::var();
        if (auto* list = j["presets"].getArray())
        {
            std::vector<double> levels; juce::AudioBuffer<float> demo (2, (int) (SR * 1.2 * 12)); demo.clear(); int di = 0;
            for (auto& pr : *list)
            {
                resetAll (p); p.reset();
                if (auto* o = pr["v"].getDynamicObject()) for (auto& kv : o->getProperties())
                    if (paramIndex (kv.name.toString()) >= 0) setP (p, kv.name.toString().toRawUTF8(), (float) (double) kv.value);
                auto r = render (p, 2.2, chord ({ 48, 55, 60, 64 }, .05, 1.4), SR, 512, {}, .3, 1.4);
                const juce::String name = pr["cat"].toString() + " / " + pr["name"].toString();
                if (r.bad) fail (name + ": NaN"); if (r.peak > 1) fail (name + ": clips"); if (db (r.rms) < -60) fail (name + ": silent");
                levels.push_back (db (r.rms));
                if (di < 12 && (levels.size() % 7) == 1) { demo.copyFrom (0, di * (int) (SR * 1.2), r.buf, 0, 0, (int) (SR * 1.2)); demo.copyFrom (1, di * (int) (SR * 1.2), r.buf, 1, 0, (int) (SR * 1.2)); ++di; }
            }
            auto sorted = levels; std::sort (sorted.begin(), sorted.end());
            const double med = sorted[sorted.size() / 2]; int in3 = 0, in6 = 0;
            for (double l : levels) { in3 += std::abs (l - med) <= 3; in6 += std::abs (l - med) <= 6; }
            std::printf ("  %d presets: median %.1f dB; within 3 dB: %d, within 6 dB: %d; quietest %.1f, loudest %.1f\n", (int) levels.size(), med, in3, in6, sorted.front(), sorted.back());
            writeWav (out.getChildFile ("05-presets.wav"), demo);
        }
        else std::printf ("  (no presets.json given)\n");
    }

    std::printf ("6. fuzz: random settings, notes, block sizes, sample rates\n");
    {
        juce::Random rnd (1234);
        for (double sr : { 22050.0, 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            p.prepareToPlay (sr, 2048); resetAll (p); p.reset();
            const int resets0 = p.resets.load();
            std::vector<Ev> e; double t = .01;
            while (t < 7) { const int n = 24 + rnd.nextInt (72); e.push_back ({ (int) (t * sr), 0, n, rnd.nextFloat() }); e.push_back ({ (int) ((t + rnd.nextDouble() * .6) * sr), 1, n, 0 }); t += rnd.nextDouble() * .12; }
            for (int i = 0; i < 40; ++i) e.push_back ({ (int) (rnd.nextDouble() * 7 * sr), 3, rnd.nextInt (16383) - 8192, 0 });
            for (int i = 0; i < 20; ++i) e.push_back ({ (int) (rnd.nextDouble() * 7 * sr), 2, rnd.nextBool() ? 1 : 64, (float) rnd.nextInt (128) });
            e.push_back ({ (int) (7.2 * sr), 2, 123, 0 }); e.push_back ({ (int) (7.2 * sr), 2, 64, 0 });
            std::sort (e.begin(), e.end(), [] (const Ev& a, const Ev& b) { return a.at < b.at; });
            int64_t nextChange = 0;
            auto r = render (p, 10, e, sr, 512, [&] (int64_t off)
            {
                if (off < nextChange || off > 7 * sr) return;
                nextChange = off + (int64_t) (rnd.nextDouble() * .05 * sr);
                for (int k = 0; k < 6; ++k)
                    if (auto* q = p.apvts.getParameter (paramDefs()[rnd.nextInt (P_COUNT)].id)) q->setValueNotifyingHost (rnd.nextFloat());
                setP (p, "syn.level", 0); setP (p, "syn.trim", 0);
            }, 0, 7, &rnd);
            const bool ok = ! r.bad && r.peak <= 1.0 && p.resets.load() == resets0;
            std::printf ("  %6.0f Hz: peak %.2f, rms %6.1f dB, engine resets %d  %s\n", sr, r.peak, db (r.rms), p.resets.load() - resets0, ok ? "ok" : "");
            if (r.bad) fail ("fuzz at " + juce::String (sr) + ": NaN");
            if (r.peak > 1.0) fail ("fuzz at " + juce::String (sr) + ": clips");
            if (p.resets.load() != resets0) fail ("fuzz at " + juce::String (sr) + ": the engine had to be reset (a NaN got as far as the output)");
            if (db (rmsOf (r.buf, 9.5, 10, sr)) > -90) fail ("fuzz at " + juce::String (sr) + ": still sounding 2.3 s after all notes off");
            if (sr == 48000) writeWav (out.getChildFile ("06-fuzz.wav"), r.buf, sr);
        }
        p.prepareToPlay (SR, 512);
    }

    std::printf ("7. extremes\n");
    {
        for (int ft = 0; ft < 7; ++ft)
        {
            resetAll (p); p.reset();
            setP (p, "syn.flt.type", (float) ft); setP (p, "syn.flt.res", 100); setP (p, "syn.flt.drive", 100); setP (p, "syn.flt.env", 100);
            setP (p, "syn.lfo.on", 1); setP (p, "syn.lfo.target", 1); setP (p, "syn.lfo.depth", 100); setP (p, "syn.lfo.rate", 20);
            setP (p, "syn.a.wave", 4); setP (p, "syn.b.wave", 1); setP (p, "syn.sub.level", 100); setP (p, "syn.noise.level", 100);
            auto r = render (p, 2, chord ({ 24, 36, 96, 108, 120 }, .02, 1.6), SR, 333, {}, .1, 1.6);
            check ("filter " + juce::String (ft) + ", full res + drive + fast sweep", r, -60);
        }
        resetAll (p); p.reset(); setP (p, "syn.bendr", 3);
        std::vector<Ev> e = chord ({ 127, 0 }, .02, 1.5); e.push_back ({ 24000, 3, 8191, 0 }); e.push_back ({ 48000, 3, -8192, 0 });
        std::sort (e.begin(), e.end(), [] (const Ev& a, const Ev& b) { return a.at < b.at; });
        check ("notes 0 and 127 bent two octaves", render (p, 2, e, SR, 512, {}, .1, 1.5), -80);
    }

    std::printf ("8. state saved and loaded back\n");
    {
        resetAll (p); setP (p, "syn.flt.cutoff", 1234); setP (p, "syn.vmode", 2); setP (p, "syn.poly", 5); p.uiExtras.getDynamicObject()->setProperty ("preset", "Test");
        juce::MemoryBlock mb; p.getStateInformation (mb);
        SynthProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
        const float c = q.apvts.getRawParameterValue ("syn.flt.cutoff")->load(), m = q.apvts.getRawParameterValue ("syn.vmode")->load(), v = q.apvts.getRawParameterValue ("syn.poly")->load();
        const bool ok = std::abs (c - 1234) < .5 && m == 2 && v == 5 && q.uiExtras["preset"].toString() == "Test";
        std::printf ("  cutoff %.1f, mode %.0f, voices %.0f, preset '%s'  %s\n", c, m, v, q.uiExtras["preset"].toString().toRawUTF8(), ok ? "ok" : "");
        if (! ok) fail ("the state didn't come back");
    }

    std::printf ("9. speed\n");
    {
        resetAll (p); p.reset(); setP (p, "syn.poly", 16);
        setP (p, "syn.a.wave", 4); setP (p, "syn.b.wave", 4); setP (p, "syn.flt.type", 6); setP (p, "syn.lfo.on", 1); setP (p, "syn.lfo.depth", 50); setP (p, "syn.char", 1);
        std::vector<Ev> e; for (int i = 0; i < 16; ++i) e.push_back ({ 0, 0, 36 + i * 4, .8f });
        auto r = render (p, 10, e, SR, 512);
        const double x = 10.0 / r.secs;
        std::printf ("  16 notes x 14 saws, vowel filter, LFO: %.1fx real time (%.1f%% of one core)\n", x, 100.0 / x);
        if (x < 3) fail ("too slow: " + juce::String (x, 1) + "x real time");
        resetAll (p); p.reset();
        auto d = render (p, 10, chord ({ 48, 52, 55, 60, 64, 67, 72, 76 }, 0, 9), SR, 512);
        std::printf ("  8 notes, the default sound: %.1fx real time\n", 10.0 / d.secs);
        p.reset();
        auto idle = render (p, 10, {}, SR, 512);
        std::printf ("  nothing playing: %.0fx real time\n", 10.0 / idle.secs);
    }

    std::printf ("10. aliasing (a saw at C8 with nothing after it)\n");
    {
        resetAll (p); p.reset(); setP (p, "syn.a.voices", 1); setP (p, "syn.b.on", 0); setP (p, "syn.sn.on", 0); setP (p, "syn.flt.on", 0); setP (p, "syn.flt.drive", 0); setP (p, "syn.level", -12);
        auto r = render (p, 1.5, chord ({ 108 }, 0, 1.4), SR, 512);
        const int N = 1 << 15, from = (int) (SR * .4);
        std::vector<std::complex<double>> y ((size_t) N);
        for (int i = 0; i < N; ++i) { const double w = .35875 - .48829 * std::cos (kTau * i / N) + .14128 * std::cos (2 * kTau * i / N) - .01168 * std::cos (3 * kTau * i / N); y[(size_t) i] = r.buf.getSample (0, from + i) * w; }
        for (size_t i = 1, j = 0; i < (size_t) N; ++i) { size_t bit = (size_t) N >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap (y[i], y[j]); }
        for (size_t len = 2; len <= (size_t) N; len <<= 1) { const double ang = -kTau / (double) len; const std::complex<double> wl (std::cos (ang), std::sin (ang)); for (size_t i = 0; i < (size_t) N; i += len) { std::complex<double> w (1); for (size_t k = 0; k < len / 2; ++k) { auto u = y[i + k], v = y[i + k + len / 2] * w; y[i + k] = u + v; y[i + k + len / 2] = u - v; w *= wl; } } }
        const double f0 = 440.0 * std::pow (2.0, (108 - 69) / 12.0);
        double fund = 0, worst = 0;
        for (int k = 1; k < N / 2; ++k)
        {
            const double f = k * SR / N, m = std::abs (y[(size_t) k]), h = f / f0, d = std::abs (h - std::round (h)) * f0;
            if (d < 15 * SR / N) { if (std::round (h) == 1) fund = std::max (fund, m); }
            else worst = std::max (worst, m);
        }
        int wk = 0; for (int k = 1; k < N / 2; ++k) { const double f = k * SR / N, h = f / f0; if (std::abs (h - std::round (h)) * f0 >= 15 * SR / N && std::abs (y[(size_t) k]) >= worst) wk = k; }
        std::printf ("  C8 (%.0f Hz): the worst alias (at %.0f Hz) is %.1f dB below the note\n", f0, wk * SR / N, db (fund / std::max (1e-12, worst)));
        if (db (fund / std::max (1e-12, worst)) < 60) fail ("the oscillator aliases");
    }

    std::printf (failures ? "\n%d FAILED\n" : "\nall good\n", failures);
    return failures ? 1 : 0;
}
