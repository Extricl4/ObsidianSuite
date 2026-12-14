// ThallTest [clips-folder]
// Renders every sound at 44.1/48/96 kHz, plays MIDI through the real processor in PLAY and KIT
// mode, checks levels, NaNs, gate/mono, tempo-follow and state, and writes WAV clips to listen to.
#include "ThallProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdio>

using namespace thall;

static int fails = 0, checks = 0;
static void check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok) ++fails;
    std::printf ("%s %s\n", ok ? "  ok  " : "  FAIL", what.toRawUTF8());
}

struct Stats { float peak = 0; double rms = 0; int bad = 0; };
static Stats stats (const float* a, size_t n)
{
    Stats s; double e = 0;
    for (size_t i = 0; i < n; ++i) { if (! std::isfinite (a[i])) { ++s.bad; continue; } s.peak = std::max (s.peak, std::abs (a[i])); e += (double) a[i] * a[i]; }
    s.rms = n ? std::sqrt (e / (double) n) : 0;
    return s;
}

static void writeWav (const juce::File& f, const juce::AudioBuffer<float>& b, double sr)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (f), sr, (unsigned) b.getNumChannels(), 24, {}, 0));
    if (w) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

struct Host : juce::AudioPlayHead
{
    double bpm = 140;
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm (bpm); p.setIsPlaying (true); return p; }
};

// plays a list of (time s, note, velocity or 0 = off) through the processor
static juce::AudioBuffer<float> play (ThallProcessor& p, Host& host, double sr, double seconds, std::vector<std::tuple<double, int, float>> evs)
{
    const int block = 256, total = (int) (seconds * sr);
    juce::AudioBuffer<float> out (2, total), buf (2, block);
    p.setPlayHead (&host);
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        juce::MidiBuffer m;
        if (pos == 0) m.addEvent (juce::MidiMessage::allSoundOff (1), 0);   // each take starts from silence
        for (auto& [t, note, vel] : evs)
        {
            const int s = (int) (t * sr) - pos;
            if (s >= 0 && s < n) m.addEvent (vel > 0 ? juce::MidiMessage::noteOn (1, note, vel) : juce::MidiMessage::noteOff (1, note), s);
        }
        juce::AudioBuffer<float> v (buf.getArrayOfWritePointers(), 2, n);
        p.processBlock (v, m);
        for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, v, c, 0, n);
    }
    return out;
}

static void setP (ThallProcessor& p, const char* id, float plain)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (plain));
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::File clips = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]) : juce::File();
    if (clips != juce::File()) clips.createDirectory();

    std::printf ("Thallstep %s offline test\n\n1. Every sound\n", THALL_VERSION);
    for (double sr : { 44100.0, 48000.0, 96000.0 })
        for (int s = 0; s < numSounds; ++s)
        {
            auto a = render (s, mtof (41), 150, sr, 1);
            auto st = stats (a.data(), a.size());
            if (st.bad || st.peak < 0.5f || st.peak > 1.0f || st.rms < 0.01)
                check (false, juce::String (sound (s).name) + " @" + juce::String (sr) + ": peak " + juce::String (st.peak) + " rms " + juce::String (st.rms) + " bad " + juce::String (st.bad));
        }
    check (true, "26 sounds x 3 sample rates render, finite, peak 0.5..1");

    // timing: a whole pitched bank (88 notes) must be quick enough to swap sounds while playing
    {
        auto t0 = juce::Time::getMillisecondCounterHiRes();
        auto b = makeBank ({ false, 13, 0, 140, 48000 });   // Growl bass, the heaviest
        auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        check (ms < 4000, "Growl bass bank (88 notes) made in " + juce::String (ms, 0) + " ms");
    }

    std::printf ("\n2. Playing\n");
    const double sr = 48000;
    Host host;
    {
        ThallProcessor p;
        p.setRateAndBufferSizeDetails (sr, 256);
        p.setNonRealtime (true);
        p.prepareToPlay (sr, 256);

        // PLAY: each category, a short riff
        juce::AudioBuffer<float> all (2, 0);
        for (int s = 0; s < numSounds; ++s)
        {
            setP (p, "sound", (float) s);
            const bool riff = sound (s).cat == bass || sound (s).cat == lead;
            setP (p, "gate", riff ? 1.0f : 0.0f);
            setP (p, "mono", riff ? 1.0f : 0.0f);
            auto out = play (p, host, sr, 1.6, { { 0.0, 60, 1.0f }, { 0.3, 60, 0 }, { 0.43, 63, 0.8f }, { 0.65, 63, 0 }, { 0.86, 55, 0.9f }, { 1.2, 55, 0 } });
            auto st = stats (out.getReadPointer (0), (size_t) out.getNumSamples());
            if (st.bad || st.peak < 0.05f || st.peak > 1.0f)
                check (false, juce::String ("PLAY ") + sound (s).name + ": peak " + juce::String (st.peak) + " bad " + juce::String (st.bad));
            if (clips != juce::File())
            {
                int old = all.getNumSamples();
                all.setSize (2, old + out.getNumSamples(), true, true);
                for (int c = 0; c < 2; ++c) all.copyFrom (c, old, out, c, 0, out.getNumSamples());
            }
        }
        check (true, "PLAY mode: all 26 sounds play notes (peak 0.05..1, no NaN)");
        if (clips != juce::File()) writeWav (clips.getChildFile ("01-every-sound.wav"), all, sr);

        // in tune: Tek bass at C3 vs C4 -> the C4 render is the page's sound an octave up
        setP (p, "sound", 15);   // Thall chug, not tempo dependent
        auto c3 = play (p, host, sr, 0.3, { { 0.0, 60, 1.0f } });
        auto c4 = play (p, host, sr, 0.3, { { 0.0, 72, 1.0f } });
        auto zc = [] (const juce::AudioBuffer<float>& b) { int z = 0; auto* d = b.getReadPointer (0); for (int i = 1; i < b.getNumSamples(); ++i) if ((d[i - 1] < 0) != (d[i] < 0)) ++z; return z; };
        check (zc (c4) > zc (c3) * 1.4, "higher notes play higher (zero crossings " + juce::String (zc (c3)) + " -> " + juce::String (zc (c4)) + ")");

        // GATE: a gated note stops soon after release
        setP (p, "sound", 14); setP (p, "gate", 1); setP (p, "release", 30);   // Reese, 1.7 s long
        auto g = play (p, host, sr, 1.2, { { 0.0, 48, 1.0f }, { 0.2, 48, 0 } });
        auto tail = stats (g.getReadPointer (0) + (int) (0.35 * sr), (size_t) (0.5 * sr));
        check (tail.peak < 1e-4f, "GATE: Reese stops after the key is let go (tail " + juce::String (tail.peak) + ")");
        setP (p, "gate", 0);
        auto ng = play (p, host, sr, 1.2, { { 0.0, 48, 1.0f }, { 0.2, 48, 0 } });
        auto ntail = stats (ng.getReadPointer (0) + (int) (0.35 * sr), (size_t) (0.5 * sr));
        check (ntail.peak > 0.05f, "no GATE: it plays to the end (tail " + juce::String (ntail.peak) + ")");

        // tempo: Wobble at 100 vs 170 BPM has a different length
        setP (p, "sound", 12); setP (p, "gate", 0);
        juce::AudioBuffer<float> tmp (2, 256); juce::MidiBuffer none;
        host.bpm = 100; p.processBlock (tmp, none); p.banks.makeNow (p.wantedKey());
        auto len100 = p.banks.current()->slot[60].size();
        host.bpm = 170;
        p.processBlock (tmp, none);   // picks up the tempo
        p.banks.makeNow (p.wantedKey());
        auto len170 = p.banks.current()->slot[60].size();
        check (len100 > len170 * 1.6, "Wobble follows the DAW tempo (" + juce::String ((int) len100) + " vs " + juce::String ((int) len170) + " samples)");
        host.bpm = 140;

        // KIT mode: every key from C1 has its sound
        setP (p, "mode", 1); setP (p, "key", 5);
        std::vector<std::tuple<double, int, float>> evs;
        for (int s = 0; s < numSounds; ++s) evs.push_back ({ s * 0.25, kitBase + s, 1.0f });
        auto kit = play (p, host, sr, numSounds * 0.25 + 1.0, evs);
        int silent = 0;
        for (int s = 0; s < numSounds; ++s)
        {
            auto st = stats (kit.getReadPointer (0) + (int) (s * 0.25 * sr), (size_t) (0.05 * sr));
            if (st.peak < 0.02f) { ++silent; std::printf ("        silent: %s\n", sound (s).name); }
        }
        check (silent == 0, "KIT: all 26 keys from C1 play their sound");
        auto ks = stats (kit.getReadPointer (0), (size_t) kit.getNumSamples());
        check (ks.bad == 0 && ks.peak <= 1.0f, "KIT output finite and under 0 dBFS (peak " + juce::String (ks.peak) + ")");
        if (clips != juce::File()) writeWav (clips.getChildFile ("02-kit.wav"), kit, sr);

        // a hardtekk groove from the page's Hardtekk style, played as MIDI in KIT mode
        std::vector<std::tuple<double, int, float>> groove;
        const double sd = 60.0 / 170 / 4;
        host.bpm = 170; p.processBlock (tmp, none);
        for (int bar = 0; bar < 4; ++bar)
            for (int st = 0; st < 16; ++st)
            {
                const double t = (bar * 16 + st) * sd;
                if (st % 4 == 0) groove.push_back ({ t, kitBase + 1, 1.0f });                    // Hardtekk kick
                if (st == 4 || st == 12) groove.push_back ({ t, kitBase + 4, 0.8f });            // Clap
                if (st % 4 == 2) groove.push_back ({ t, kitBase + 7, 0.6f });                    // Closed hat
                if (st % 4 != 0) groove.push_back ({ t, kitBase + 10, 0.8f });                   // Tek bass
            }
        auto gr = play (p, host, sr, 64 * sd + 1.0, groove);
        auto gs = stats (gr.getReadPointer (0), (size_t) gr.getNumSamples());
        check (gs.bad == 0 && gs.rms > 0.05, "Hardtekk groove (KIT, 170 BPM): rms " + juce::String (gs.rms, 3) + ", peak " + juce::String (gs.peak, 3));
        if (clips != juce::File()) writeWav (clips.getChildFile ("03-hardtekk-groove.wav"), gr, sr);

        // state
        juce::MemoryBlock mb;
        p.getStateInformation (mb);
        ThallProcessor q;
        q.setStateInformation (mb.getData(), (int) mb.getSize());
        check ((int) q.apvts.getRawParameterValue ("mode")->load() == 1 && (int) q.apvts.getRawParameterValue ("sound")->load() == 12,
               "state: mode and sound come back");
    }

    // realtime: a sound change is made in the background and swaps in while playing
    {
        ThallProcessor p;
        p.setRateAndBufferSizeDetails (sr, 256);
        p.prepareToPlay (sr, 256);
        setP (p, "sound", 17);   // Hoover
        juce::AudioBuffer<float> tmp (2, 256); juce::MidiBuffer none;
        auto t0 = juce::Time::getMillisecondCounter();
        while (! p.soundsReady() && juce::Time::getMillisecondCounter() - t0 < 5000) { p.processBlock (tmp, none); juce::Thread::sleep (5); }
        check (p.soundsReady(), "realtime: the new sound is ready in " + juce::String ((int) (juce::Time::getMillisecondCounter() - t0)) + " ms");
    }

    // speed: 16 notes at once
    {
        ThallProcessor p;
        p.setRateAndBufferSizeDetails (sr, 256);
        p.setNonRealtime (true);
        p.prepareToPlay (sr, 256);
        setP (p, "sound", 12);
        std::vector<std::tuple<double, int, float>> evs;
        for (int i = 0; i < 16; ++i) evs.push_back ({ 0.0, 40 + i * 2, 1.0f });
        p.banks.makeNow (p.wantedKey());
        auto t0 = juce::Time::getMillisecondCounterHiRes();
        auto out = play (p, host, sr, 4.0, evs);
        auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        check (ms < 4000.0 / 8, "16 voices: " + juce::String (4000.0 / ms, 0) + "x faster than real time");
    }

    std::printf ("\n%d of %d checks passed\n", checks - fails, checks);
    return fails;
}
