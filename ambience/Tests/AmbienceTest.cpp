// =============================================================================
//  Obsidian Ambience: offline test (no host, no window).
//    AmbienceTest <out folder> [--clips]
//  Plays MIDI through the plugin and checks what comes out: the drone waits
//  for keys and fades when you let go, POLY / MONO / LEGATO pick the right
//  notes, the sustain pedal holds, every voice and CHARACTER plays clean and
//  about as loud as CLEAN, the state survives a save and a load, and the CPU.
//  With --clips it also writes listening clips (WAV) into the folder.
//  Exit code: the number of failed checks.
// =============================================================================
#include "PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdio>

using namespace obs::amb;
namespace
{
constexpr double SR = 48000.0;
constexpr int BLOCK = 512;

struct Report
{
    int fails = 0, passes = 0;
    void check (bool ok, const juce::String& msg) { std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", msg.toRawUTF8()); std::fflush (stdout); ok ? ++passes : ++fails; }
};

struct Ev { double t; juce::MidiMessage m; };
struct Out
{
    std::vector<float> L, R;
    float rmsDb (double a = 0, double b = 1.0e9) const
    {
        const size_t i0 = (size_t) juce::jlimit (0.0, (double) L.size(), a * SR), i1 = (size_t) juce::jlimit (0.0, (double) L.size(), b * SR);
        double s = 0; for (size_t i = i0; i < i1; ++i) s += 0.5 * ((double) L[i] * L[i] + (double) R[i] * R[i]);
        return i1 > i0 ? (float) (10.0 * std::log10 (s / (double) (i1 - i0) + 1.0e-20)) : -200.f;
    }
    float peak() const { float p = 0; for (size_t i = 0; i < L.size(); ++i) p = std::max (p, std::max (std::abs (L[i]), std::abs (R[i]))); return p; }
    bool finite() const { for (size_t i = 0; i < L.size(); ++i) if (! std::isfinite (L[i]) || ! std::isfinite (R[i])) return false; return true; }
};

void setP (AmbienceProcessor& p, const juce::String& id, float real)
{
    auto* rp = p.state().getParameter (id);
    jassert (rp != nullptr);
    if (rp != nullptr) rp->setValueNotifyingHost (rp->convertTo0to1 (real));
}
float getP (AmbienceProcessor& p, const juce::String& id) { auto* rp = p.state().getParameter (id); return rp->convertFrom0to1 (rp->getValue()); }

/** Renders `secs`, playing the events at their times. probe(t) runs after each block (for reading the engine). */
Out render (AmbienceProcessor& p, double secs, std::vector<Ev> ev, std::function<void (double)> probe = {}, double* cpu = nullptr)
{
    std::sort (ev.begin(), ev.end(), [] (const Ev& a, const Ev& b) { return a.t < b.t; });
    Out o; juce::AudioBuffer<float> buf (2, BLOCK); juce::MidiBuffer mb;
    const int total = (int) (secs * SR); size_t next = 0; double used = 0;
    for (int pos = 0; pos < total; pos += BLOCK)
    {
        mb.clear();
        while (next < ev.size() && ev[next].t * SR < pos + BLOCK) { mb.addEvent (ev[next].m, juce::jlimit (0, BLOCK - 1, (int) (ev[next].t * SR) - pos)); ++next; }
        const auto t0 = juce::Time::getHighResolutionTicks();
        p.processBlock (buf, mb);
        used += juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
        for (int i = 0; i < BLOCK && pos + i < total; ++i) { o.L.push_back (buf.getSample (0, i)); o.R.push_back (buf.getSample (1, i)); }
        if (probe) probe ((pos + BLOCK) / SR);
    }
    if (cpu != nullptr) *cpu = used / secs;
    return o;
}

juce::MidiMessage on (int n, float v = 0.8f) { return juce::MidiMessage::noteOn (1, n, v); }
juce::MidiMessage off (int n) { return juce::MidiMessage::noteOff (1, n); }
juce::MidiMessage pedal (bool down) { return juce::MidiMessage::controllerEvent (1, 64, down ? 127 : 0); }

/** A chord held from t for len seconds. */
void chord (std::vector<Ev>& ev, double t, double len, std::initializer_list<int> notes, float vel = 0.75f)
{
    for (int n : notes) { ev.push_back ({ t, on (n, vel) }); ev.push_back ({ t + len, off (n) }); }
}

void writeWav (const juce::File& f, const Out& o)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
    if (os == nullptr) return;
    std::unique_ptr<juce::OutputStream> stream = std::move (os);
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (SR).withNumChannels (2).withBitsPerSample (24));
    if (writer == nullptr) return;
    juce::AudioBuffer<float> b (2, (int) o.L.size());
    for (int i = 0; i < b.getNumSamples(); ++i) { b.setSample (0, i, o.L[(size_t) i]); b.setSample (1, i, o.R[(size_t) i]); }
    writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

std::unique_ptr<AmbienceProcessor> fresh()
{
    auto p = std::make_unique<AmbienceProcessor>();
    p->setPlayConfigDetails (0, 2, SR, BLOCK);
    p->prepareToPlay (SR, BLOCK);
    return p;
}
/** Only the drone (no bed, no events, no space): for checking what the keys do. */
void droneOnly (AmbienceProcessor& p) { setP (p, "atm.bed.on", 0); setP (p, "atm.tex.on", 0); setP (p, "atm.space", 0); setP (p, "atm.evolve", 0); }
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::File outDir = juce::File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "ambience-test");
    outDir.createDirectory();
    bool clips = false; for (int i = 2; i < argc; ++i) if (juce::String (argv[i]) == "--clips") clips = true;
    Report r;
    std::printf ("Obsidian Ambience %s: offline test\n\n", AmbienceProcessor::versionString().toRawUTF8());

    // ---- the drone waits for keys, and fades when you let go
    {
        auto p = fresh(); droneOnly (*p);
        const auto o = render (*p, 9.0, { { 2.0, on (48) }, { 4.0, off (48) } });
        const float before = o.rmsDb (0.5, 2.0), playing = o.rmsDb (2.5, 4.0), after = o.rmsDb (8.0, 9.0);
        r.check (before < -90.f && playing > -33.f && playing < -6.f && after < playing - 30.f,
                 juce::String::formatted ("the drone is silent before a key (%.0f dB), plays it (%.1f dB) and fades when you let go (%.0f dB 4 s later)", before, playing, after));
    }
    // ---- which notes: POLY, MONO, LEGATO, the pedal
    {
        auto p = fresh(); droneOnly (*p);
        float root1 = -1, root2 = -1, root3 = -1;
        render (*p, 3.0, { { 0.2, on (60) }, { 0.2, on (52) }, { 0.2, on (55) }, { 1.2, off (52) } },
                [&] (double t) { if (t > 1.0 && root1 < 0) root1 = p->droneRoot(); if (t > 2.0 && root2 < 0) root2 = p->droneRoot(); });
        r.check ((int) root1 == 52 && (int) root2 == 55, juce::String::formatted ("POLY: a played chord sits on its lowest key (E3 = 52: %d), and moves when that key lets go (G3 = 55: %d)", (int) root1, (int) root2));

        auto m = fresh(); droneOnly (*m); setP (*m, "amb.voice", 1);
        root1 = root2 = root3 = -1;
        render (*m, 3.0, { { 0.2, on (48) }, { 0.8, on (55) }, { 1.6, off (55) } },
                [&] (double t) { if (t > 0.6 && root1 < 0) root1 = m->droneRoot(); if (t > 1.4 && root2 < 0) root2 = m->droneRoot(); if (t > 2.4 && root3 < 0) root3 = m->droneRoot(); });
        r.check ((int) root1 == 48 && (int) root2 == 55 && (int) root3 == 48, juce::String::formatted ("MONO: the newest key plays (48 -> 55: %d %d), and back to the held one (48: %d)", (int) root1, (int) root2, (int) root3));

        auto s = fresh(); droneOnly (*s);
        const auto o = render (*s, 7.0, { { 0.2, pedal (true) }, { 0.3, on (50) }, { 0.8, off (50) }, { 3.0, pedal (false) } });
        r.check (o.rmsDb (2.0, 3.0) > -45.f && o.rmsDb (6.5, 7.0) < o.rmsDb (2.0, 3.0) - 25.f,
                 juce::String::formatted ("the sustain pedal holds a key you let go (%.1f dB), and lets it go with the pedal (%.0f dB)", o.rmsDb (2.0, 3.0), o.rmsDb (6.5, 7.0)));

        // LEGATO: a new key while one is held doesn't bow again (no dip)
        auto l = fresh(); droneOnly (*l); setP (*l, "amb.voice", 2); setP (*l, "atm.drn.voice", 1);
        const auto lo = render (*l, 4.0, { { 0.2, on (48) }, { 2.0, on (50) }, { 2.05, off (48) } });
        const float pre = lo.rmsDb (1.6, 2.0), dip = lo.rmsDb (2.05, 2.3);
        auto mm = fresh(); droneOnly (*mm); setP (*mm, "amb.voice", 1); setP (*mm, "atm.drn.voice", 1);
        const auto mo = render (*mm, 4.0, { { 0.2, on (48) }, { 2.0, on (50) }, { 2.05, off (48) } });
        r.check (dip > pre - 3.5f && mo.rmsDb (2.05, 2.3) < dip - 3.f,
                 juce::String::formatted ("LEGATO glides on without bowing again (%.1f -> %.1f dB); MONO bows each new key (%.1f dB)", pre, dip, mo.rmsDb (2.05, 2.3)));
    }
    // ---- MIDI off: the drone hangs on KEY by itself, like in the Suite
    {
        auto p = fresh(); droneOnly (*p); setP (*p, "atm.drn.follow", 0); setP (*p, "syn.key", 9);
        float root = -1;
        const auto o = render (*p, 3.0, {}, [&] (double t) { if (t > 2.0 && root < 0) root = p->droneRoot(); });
        r.check (o.rmsDb (1.5, 3.0) > -50.f && ((int) root % 12) == 9, juce::String::formatted ("with MIDI off the drone plays by itself on KEY (A: root %d, %.1f dB)", (int) root, o.rmsDb (1.5, 3.0)));
    }
    // ---- every voice and every CHARACTER: clean, and about as loud as CLEAN
    {
        bool ok = true; float lo = 0, hi = -200; juce::String bad;
        for (int v = 0; v < obs::atmosdefs::kVoices; ++v)
        {
            auto p = fresh(); setP (*p, "atm.drn.voice", (float) v);
            const auto o = render (*p, 3.0, [] { std::vector<Ev> e; chord (e, 0.1, 2.6, { 52, 59, 64 }); return e; }());
            const float d = o.rmsDb (1.0, 2.6); lo = std::min (lo, d); hi = std::max (hi, d);
            if (! o.finite() || o.peak() >= 0.96f || d < -43.f || d > -6.f) { ok = false; bad << " voice " << v << " (" << juce::String (d, 1) << " dB)"; }
        }
        r.check (ok, "every drone voice plays a chord, clean (" + juce::String (lo, 1) + " .. " + juce::String (hi, 1) + " dB)" + bad);

        float clean = 0; ok = true; bad.clear(); juce::String levels;
        for (int c = 0; c < Character::kModes; ++c)
        {
            auto p = fresh(); setP (*p, "amb.char", (float) c);
            const auto o = render (*p, 4.0, [] { std::vector<Ev> e; chord (e, 0.1, 3.8, { 48, 55, 63 }); return e; }());
            const float d = o.rmsDb (1.0, 3.8);
            if (c == 0) clean = d;
            levels << " " << juce::String (d - clean, 1);
            if (! o.finite() || o.peak() >= 1.f || std::abs (d - clean) > 3.f) { ok = false; bad << " mode " << c; }
        }
        r.check (ok, "every CHARACTER plays clean and within 3 dB of CLEAN (dB:" + levels + ")" + bad);
    }
    // ---- 24 random settings, extremes included, with keys played: finite and under 0 dBFS
    {
        juce::Random rnd (7); bool ok = true; float worst = 0; juce::String bad;
        for (int k = 0; k < 24; ++k)
        {
            auto p = fresh();
            for (const auto& info : paramInfos())
            {
                if (info.id == "atm.on") continue;
                const float x = k < 4 ? (k % 2 ? 1.f : 0.f) : rnd.nextFloat();
                float v = info.min + x * (info.max - info.min);
                if (info.kind != ParamInfo::Float) v = std::round (v);
                setP (*p, info.id, v);
            }
            setP (*p, "atm.level", k < 4 ? 6.f : -6.f);
            const auto o = render (*p, 1.5, [] { std::vector<Ev> e; chord (e, 0.05, 1.2, { 40, 47, 52, 59, 64 }, 1.f); return e; }());
            worst = std::max (worst, o.peak());
            if (! o.finite() || o.peak() > 0.96f) { ok = false; bad << " #" << k; }
        }
        r.check (ok, juce::String::formatted ("24 random settings (and everything at both ends, OUTPUT +6 dB) stay finite and under -0.4 dBFS (peak %.1f dB)", 20.f * std::log10 (worst + 1.0e-9f)) + bad);
    }
    // ---- the state: a project saves and loads every setting and the page's own state
    {
        auto a = fresh();
        setP (*a, "atm.drn.voice", 2); setP (*a, "atm.size", 91); setP (*a, "amb.char", 3); setP (*a, "amb.voice", 2); setP (*a, "syn.key", 7); setP (*a, "atm.shimmer", 40);
        a->setUiState ("{\"mood\":3,\"scene\":{\"name\":\"Gates of Heaven\",\"idx\":18,\"cat\":\"DREAM\"}}");
        juce::MemoryBlock mb; a->getStateInformation (mb);
        auto b = fresh(); b->setStateInformation (mb.getData(), (int) mb.getSize());
        bool same = true;
        for (const auto& info : paramInfos()) if (std::abs (getP (*a, info.id) - getP (*b, info.id)) > 1.0e-3f) { same = false; std::printf ("   %s differs\n", info.id.toRawUTF8()); }
        r.check (same && b->uiState() == a->uiState(), "a saved project comes back the same (every setting, the scene's name and the mood)");
    }
    // ---- CPU: the heaviest world (rain, a 4-note choir played, metal events at full density, the biggest space, shimmer, VHS)
    {
        auto p = fresh();
        setP (*p, "atm.bed.type", 2); setP (*p, "atm.bed.motion", 100); setP (*p, "atm.drn.voice", 2); setP (*p, "atm.tex.on", 1); setP (*p, "atm.tex.type", 3);
        setP (*p, "atm.tex.density", 100); setP (*p, "atm.size", 100); setP (*p, "atm.space", 100); setP (*p, "atm.shimmer", 100); setP (*p, "atm.grit", 80); setP (*p, "amb.char", 3);
        double cpu = 0;
        render (*p, 4.0, [] { std::vector<Ev> e; chord (e, 0.05, 3.9, { 40, 52, 55, 59 }); return e; }(), {}, &cpu);
        r.check (cpu < 0.25, juce::String::formatted ("heaviest world: %.1f %% of one core", cpu * 100.0));
    }

    // ---- listening clips
    if (clips)
    {
        std::printf ("\nwriting clips to %s\n", outDir.getFullPathName().toRawUTF8());
        // Em - C - G - D, each chord 4 s (the way you'd play pads in a piano roll)
        auto progression = [] (double start, float vel = 0.75f) {
            std::vector<Ev> e;
            chord (e, start + 0.0, 3.9, { 40, 52, 55, 59 }, vel);
            chord (e, start + 4.0, 3.9, { 36, 52, 55, 60 }, vel);
            chord (e, start + 8.0, 3.9, { 43, 50, 55, 59 }, vel);
            chord (e, start + 12.0, 3.9, { 38, 50, 54, 57 }, vel);
            return e; };
        struct Clip { const char* name; std::vector<std::pair<const char*, float>> set; int kind; };   // kind 0: progression, 1: legato line, 2: one key
        const std::vector<Clip> list = {
            { "01 Strings - Em C G D",          { { "atm.drn.voice", 1 }, { "atm.drn.motion", 35 } }, 0 },
            { "02 Choir - Em C G D",            { { "atm.drn.voice", 2 }, { "atm.drn.motion", 40 } }, 0 },
            { "03 Angels - Em C G D",           { { "atm.drn.voice", 9 }, { "atm.shimmer", 30 } }, 0 },
            { "04 Pad - Em C G D",              { { "atm.drn.voice", 8 } }, 0 },
            { "05 Glass - Em C G D",            { { "atm.drn.voice", 3 } }, 0 },
            { "06 Pipe organ - Em C G D",       { { "atm.drn.voice", 7 }, { "atm.drn.tone", 60 } }, 0 },
            { "07 Strings - legato line",       { { "atm.drn.voice", 1 }, { "amb.voice", 2 }, { "atm.drn.chord", 0 }, { "atm.drn.motion", 45 } }, 1 },
            { "08 Choir - one key, CHORD Min9", { { "atm.drn.voice", 2 }, { "atm.drn.chord", 13 } }, 2 },
            { "09 Heaven - angels, shimmer texture, space shimmer",
              { { "atm.drn.voice", 9 }, { "atm.tex.on", 1 }, { "atm.tex.type", 4 }, { "atm.tex.density", 45 }, { "atm.tex.level", 55 }, { "atm.shimmer", 55 }, { "atm.size", 88 }, { "atm.space", 65 } }, 0 },
            { "10 Strings - ANALOG",            { { "atm.drn.voice", 1 }, { "amb.char", 1 } }, 0 },
            { "11 Pad - 8-BIT",                 { { "atm.drn.voice", 8 }, { "amb.char", 2 } }, 0 },
            { "12 Choir - VHS",                 { { "atm.drn.voice", 2 }, { "amb.char", 3 } }, 0 },
            { "13 Dread - abyss, heartbeat, rumble",
              { { "atm.drn.voice", 4 }, { "atm.bed.type", 4 }, { "atm.bed.level", 50 }, { "atm.tex.on", 1 }, { "atm.tex.type", 6 }, { "atm.tex.density", 35 }, { "atm.grit", 30 }, { "amb.char", 3 } }, 2 },
        };
        for (const auto& c : list)
        {
            auto p = fresh();
            for (auto& [id, v] : c.set) setP (*p, id, v);
            std::vector<Ev> e;
            if (c.kind == 0) e = progression (0.3);
            else if (c.kind == 1)
            {
                const int line[] = { 64, 66, 67, 71, 69, 67, 66, 64, 62, 64 };
                double t = 0.3;
                for (int k = 0; k < 10; ++k) { const double len = k == 9 ? 3.0 : 1.2; e.push_back ({ t, on (line[k], 0.7f) }); e.push_back ({ t + len + 0.05, off (line[k]) }); t += len; }
            }
            else chord (e, 0.3, 11.0, { 45 });
            const auto o = render (*p, c.kind == 2 ? 16.0 : 21.0, e);
            writeWav (outDir.getChildFile (juce::String (c.name) + ".wav"), o);
            std::printf ("  %-55s %6.1f dB rms, peak %5.1f dB\n", c.name, o.rmsDb(), 20.f * std::log10 (o.peak() + 1.0e-9f));
        }
    }

    std::printf ("\n%d passed, %d failed\n", r.passes, r.fails);
    return r.fails;
}
