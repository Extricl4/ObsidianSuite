// HubTest: runs Obsidian Hub without a DAW.
//   HubTest <id>=<instrument .zip or .vst3> ...  [--network]
// For each instrument: installs it into a scratch library (like the INSTALL button does with a
// download), loads it into the hub, plays MIDI through it, checks the sound, saves and restores the
// project state, then installs it again as a newer build and checks UPDATE swaps it in with the
// sound kept. Also checks the release-list parsing, the catalog, a project whose instrument is
// missing, and (with --network) the real GitHub release list.
#include "HubProcessor.h"
#include <cstdio>

using namespace hub;

static int fails = 0, checks = 0;
static void check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok) ++fails;
    std::printf ("%s %s\n", ok ? "  ok  " : "  FAIL", what.toRawUTF8());
    std::fflush (stdout);
}

struct Host : juce::AudioPlayHead
{
    juce::int64 samples = 0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p; p.setBpm (140); p.setIsPlaying (true); p.setTimeInSamples (samples);
        p.setTimeInSeconds ((double) samples / 48000.0); p.setPpqPosition ((double) samples / 48000.0 * 140.0 / 60.0);
        p.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        return p;
    }
};

// plays a chord + a melody through the hub for `seconds`; returns {rms, peak, bad samples}
static std::tuple<double, float, int> playThrough (HubProcessor& hub, double seconds, int firstNote)
{
    const double sr = 48000; const int block = 512;
    Host host;
    hub.setPlayHead (&host);
    juce::AudioBuffer<float> buf (2, block);
    double e = 0; float peak = 0; int bad = 0; juce::int64 n = 0;
    const int total = (int) (seconds * sr);
    for (int pos = 0; pos < total; pos += block)
    {
        juce::MidiBuffer m;
        auto at = [&] (double t) { return (int) (t * sr) - pos; };
        auto in = [&] (double t) { auto s = at (t); return s >= 0 && s < block; };
        for (int k = 0; k < 3; ++k)
        {
            const int note = firstNote + k * 4;
            if (in (0.05 + k * 0.4)) m.addEvent (juce::MidiMessage::noteOn (1, note, 0.9f), at (0.05 + k * 0.4));
            if (in (0.3 + k * 0.4))  m.addEvent (juce::MidiMessage::noteOff (1, note), at (0.3 + k * 0.4));
        }
        if (in (1.4)) for (int nn : { 0, 3, 7 }) m.addEvent (juce::MidiMessage::noteOn (1, firstNote + nn, 0.8f), at (1.4));
        if (in (2.4)) for (int nn : { 0, 3, 7 }) m.addEvent (juce::MidiMessage::noteOff (1, firstNote + nn), at (2.4));
        buf.clear();
        hub.processBlock (buf, m);
        host.samples += block;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < block; ++i)
            {
                const float v = buf.getSample (c, i);
                if (! std::isfinite (v)) { ++bad; continue; }
                e += (double) v * v; peak = std::max (peak, std::abs (v)); ++n;
            }
        // let the hosted instrument's own background threads (sound makers) run, like a real DAW would
        if (pos == 0) juce::Thread::sleep (300);
    }
    return { n ? std::sqrt (e / (double) n) : 0.0, peak, bad };
}

static const char* kReleasesJson = R"JSON([
 {"tag_name":"synth-build-3","name":"Obsidian Synth 0.1.0 (build 3)","draft":false,"published_at":"2026-12-14T19:00:00Z",
  "assets":[{"name":"ObsidianSynth-0.1.0-Windows-VST3.zip","browser_download_url":"https://github.com/Extricl4/ObsidianSuite/releases/download/t/s3.zip","size":100},{"name":"ObsidianSynth-0.1.0-Setup.exe","browser_download_url":"https://github.com/Extricl4/ObsidianSuite/releases/download/t/s3.exe","size":200}]},
 {"tag_name":"synth-build-12","name":"Obsidian Synth 0.1.1 (build 12)","draft":false,"published_at":"2026-12-15T19:00:00Z",
  "assets":[{"name":"ObsidianSynth-0.1.1-Windows-VST3.zip","browser_download_url":"https://github.com/Extricl4/ObsidianSuite/releases/download/t/s12.zip","size":100}]},
 {"tag_name":"synth-build-13","name":"draft","draft":true,"assets":[{"name":"a-Windows-VST3.zip","browser_download_url":"https://github.com/Extricl4/ObsidianSuite/releases/download/t/d.zip"}]},
 {"tag_name":"build-68","name":"Build 68 (0.2.0)","draft":false,"assets":[{"name":"ObsidianAmpSuite-Setup.exe","browser_download_url":"https://github.com/Extricl4/ObsidianSuite/releases/download/t/amp.exe"}]},
 {"tag_name":"orpheus-build-9","name":"evil","draft":false,"assets":[{"name":"x-Windows-VST3.zip","browser_download_url":"https://evil.example/x.zip"}]},
 {"tag_name":"ambience-build-2","body":"notes\n<!-- hub\nsha256: ObsidianAmbience-0.1.0-Windows-VST3.zip 0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n-->","name":"Obsidian Ambience 0.1.0 (build 2)","draft":false,"assets":[{"name":"ObsidianAmbience-0.1.0-Windows-VST3.zip","browser_download_url":"https://github.com/Extricl4/ObsidianSuite/releases/download/t/a2.zip","size":5}]},
 {"tag_name":"hub-build-4","name":"Obsidian Hub 0.1.0 (build 4)","draft":false,"assets":[{"name":"ObsidianHub-0.1.0-Setup.exe","browser_download_url":"https://github.com/Extricl4/ObsidianSuite/releases/download/t/h4.exe","size":5}]}
])JSON";

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    auto scratch = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("ObsidianHubTest-" + juce::String (juce::Time::currentTimeMillis()));
    scratch.createDirectory();
   #if JUCE_WINDOWS
    _putenv_s ("OBS_HUB_LIBRARY", scratch.getFullPathName().toRawUTF8());
   #else
    setenv ("OBS_HUB_LIBRARY", scratch.getFullPathName().toRawUTF8(), 1);
   #endif
    std::printf ("Obsidian Hub %s test (library: %s)\n\n1. Catalog and updates\n", OBS_HUB_VERSION, scratch.getFullPathName().toRawUTF8());

    auto cat = builtInCatalog();
    check (cat.size() >= 4 && findInstrument (cat, "synth") && findInstrument (cat, "ambience") && findInstrument (cat, "orpheus") && findInstrument (cat, "thallstep"),
           "built-in catalog has Obsidian Synth, Obsidian Ambience, ORPHEUS and Thallstep (" + juce::String (cat.size()) + ")");

    juce::StringArray prefixes { kHubTag };
    for (auto& i : cat) prefixes.add (i.tagPrefix);
    auto rel = parseReleases (kReleasesJson, prefixes);
    check (rel["synth-build-"].build == 12 && rel["synth-build-"].version == "0.1.1" && rel["synth-build-"].zipUrl.endsWith ("/s12.zip"),
           "newest release per instrument: synth build 12 (not 3, not the draft 13)");
    check (rel["ambience-build-"].build == 2 && rel["hub-build-"].setupUrl.endsWith ("/h4.exe") && rel.count ("orpheus-build-") == 0,
           "ambience build 2, hub installer found, ORPHEUS's download from another site refused");
    check (rel["ambience-build-"].zipSha.startsWith ("0123456789abcdef"), "checksums read from the release notes");
    check (rel.count ("build-") == 0, "the Amp Suite's own build-<n> releases are ignored");

    bool network = false;
    struct Arg { juce::String id; juce::File file; };
    juce::Array<Arg> args;
    for (int i = 1; i < argc; ++i)
    {
        juce::String a (argv[i]);
        if (a == "--network") { network = true; continue; }
        if (a.contains ("="))
            args.add ({ a.upToFirstOccurrenceOf ("=", false, false), juce::File::getCurrentWorkingDirectory().getChildFile (a.fromFirstOccurrenceOf ("=", false, false)) });
    }

    if (network)
    {
        juce::SharedResourcePointer<UpdateService> up;
        up->checkNow();
        auto t0 = juce::Time::getMillisecondCounter();
        while (up->state() == UpdateService::State::checking && juce::Time::getMillisecondCounter() - t0 < 30000)
            juce::Thread::sleep (100);
        check (up->state() == UpdateService::State::done, "GitHub release list: " + up->statusText());
        for (auto& i : up->catalog())
        {
            auto r = up->releaseFor (i.tagPrefix);
            std::printf ("        %-18s %s\n", i.name.toRawUTF8(), r.valid() ? (r.tag + "  " + r.version + (r.setupUrl.isNotEmpty() ? "  +installer" : "")).toRawUTF8() : "no release yet");
        }
        // the real download + unpack path (what INSTALL / UPDATE do), for every instrument with a release
        for (auto& i : up->catalog())
        {
            auto r = up->releaseFor (i.tagPrefix);
            if (! r.valid() || r.zipUrl.isEmpty()) continue;
            auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("hubtest-" + r.tag + ".zip");
            juce::String err;
            Library::Job job;
            bool ok = downloadFile (r.zipUrl, tmp, &job, r.zipSize, err);
            juce::SharedResourcePointer<Library> lib;
            auto inst = ok ? lib->installFrom (tmp, i, r, err) : Installed();
            tmp.deleteFile();
            check (inst.valid(), i.name + ": downloads " + r.tag + " (" + juce::String (r.zipSize / 1024) + " KB) and unpacks " + (inst.valid() ? inst.vst3.getFileName() : err)
                   + (r.zipSha.isNotEmpty() ? " (checksum ok)" : ""));
            if (inst.valid()) inst.vst3.getParentDirectory().deleteRecursively();   // the checks below start from an empty library
        }
    }

    std::printf ("\n2. Instruments in the hub\n");
    for (auto& a : args)
    {
        auto* ins = findInstrument (cat, a.id);
        if (ins == nullptr || ! a.file.exists()) { check (false, "unknown instrument or missing file: " + a.id + "=" + a.file.getFullPathName()); continue; }
        std::printf ("  -- %s (%s)\n", ins->name.toRawUTF8(), a.file.getFileName().toRawUTF8());

        juce::SharedResourcePointer<Library> lib;
        ReleaseInfo meta; meta.tag = ins->tagPrefix + "1"; meta.build = 1; meta.version = "0.1.0"; meta.title = ins->name + " 0.1.0 (build 1)";
        juce::String err;
        auto inst = lib->installFrom (a.file, *ins, meta, err);
        check (inst.valid() && inst.build == 1, "installed into the library: " + (inst.valid() ? inst.vst3.getFullPathName() : err));
        if (! inst.valid()) continue;

        auto hubP = std::make_unique<HubProcessor>();
        hubP->setRateAndBufferSizeDetails (48000, 512);
        hubP->prepareToPlay (48000, 512);
        auto t0 = juce::Time::getMillisecondCounter();
        bool ok = hubP->loadInstrument (a.id, err);
        check (ok, "loads in the hub (" + juce::String ((int) (juce::Time::getMillisecondCounter() - t0)) + " ms)" + (ok ? juce::String() : ": " + err));
        if (! ok) continue;
        check (hubP->instrument()->acceptsMidi() && hubP->instrument()->getTotalNumOutputChannels() >= 1,
               "it's an instrument: " + hubP->instrument()->getName() + ", " + juce::String (hubP->instrument()->getTotalNumOutputChannels()) + " outputs");

        auto [rms, peak, bad] = playThrough (*hubP, 3.0, 60);
        check (bad == 0 && rms > 1e-4 && peak <= 1.5f, "MIDI in, sound out: rms " + juce::String (rms, 4) + ", peak " + juce::String (peak, 3) + ", bad " + juce::String (bad));

        // project save + reopen
        juce::MemoryBlock project;
        hubP->getStateInformation (project);
        auto reopened = std::make_unique<HubProcessor>();
        reopened->setRateAndBufferSizeDetails (48000, 512);
        reopened->prepareToPlay (48000, 512);
        reopened->setStateInformation (project.getData(), (int) project.getSize());
        check (reopened->currentId() == a.id && reopened->instrument() != nullptr, "project reopens with " + ins->name + " loaded");
        auto [rms2, peak2, bad2] = playThrough (*reopened, 3.0, 60);
        check (bad2 == 0 && rms2 > 1e-4, "reopened project plays: rms " + juce::String (rms2, 4));
        juce::MemoryBlock a1, a2;
        hubP->instrument()->getStateInformation (a1);
        reopened->instrument()->getStateInformation (a2);
        check (a1.getSize() > 0 && a2.getSize() > 0, "instrument state saved inside the project (" + juce::String ((int) a1.getSize()) + " bytes)");
        reopened.reset();

        // UPDATE: a newer build arrives while it's loaded
        ReleaseInfo meta2 = meta; meta2.tag = ins->tagPrefix + "2"; meta2.build = 2; meta2.version = "0.1.1";
        auto inst2 = lib->installFrom (a.file, *ins, meta2, err);
        check (inst2.valid() && lib->best (*ins).build == 2, "newer build installed next to the old one (" + juce::String (lib->installedVersions (*ins).size()) + " versions kept)");
        ok = hubP->reloadNewest (err);
        check (ok && hubP->currentInstall().build == 2, "UPDATE swaps the loaded instrument to build 2" + (ok ? juce::String() : ": " + err));
        auto [rms3, peak3, bad3] = playThrough (*hubP, 3.0, 60);
        check (bad3 == 0 && rms3 > 1e-4, "still plays after the update: rms " + juce::String (rms3, 4));

        // a third build: the oldest is removed (nothing holds it), the loaded one stays
        ReleaseInfo meta3 = meta; meta3.tag = ins->tagPrefix + "3"; meta3.build = 3;
        lib->installFrom (a.file, *ins, meta3, err);
        auto vs = lib->installedVersions (*ins);
        check (vs.size() == 2 && vs[0].build == 3, "old versions cleaned up (keeps 2: builds " + juce::String (vs[0].build) + ", " + juce::String (vs.size() > 1 ? vs[1].build : -1) + ")");

        hubP->unloadInstrument();
        check (hubP->instrument() == nullptr, "unloads cleanly");
        hubP.reset();
    }

    std::printf ("\n3. A project whose instrument isn't installed\n");
    {
        HubProcessor h;
        h.prepareToPlay (48000, 512);
        juce::XmlElement x ("OBSIDIAN_HUB");
        x.setAttribute ("instrument", "orpheus");
        juce::MemoryBlock st ("secret sound", 12);
        x.setAttribute ("state", st.toBase64Encoding());
        juce::MemoryBlock blob;
        juce::AudioProcessor::copyXmlToBinary (x, blob);
        // only if ORPHEUS wasn't installed above
        juce::SharedResourcePointer<Library> lib;
        if (! lib->best (*findInstrument (cat, "orpheus")).valid())
        {
            h.setStateInformation (blob.getData(), (int) blob.getSize());
            check (h.instrument() == nullptr && h.missingInstrument() == "orpheus", "says ORPHEUS is missing, plays silence");
            juce::MemoryBlock again;
            h.getStateInformation (again);
            auto y = juce::AudioProcessor::getXmlFromBinary (again.getData(), (int) again.getSize());
            check (y != nullptr && y->getStringAttribute ("instrument") == "orpheus" && y->getStringAttribute ("state") == st.toBase64Encoding(),
                   "saving the project keeps ORPHEUS's sound for later");
        }
        juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m;
        h.processBlock (b, m);
        check (b.getMagnitude (0, 512) == 0.0f, "an empty slot is silent");
    }

    scratch.deleteRecursively();
    std::printf ("\n%d of %d checks passed\n", checks - fails, checks);
    return fails;
}
