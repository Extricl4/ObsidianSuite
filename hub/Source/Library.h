#pragma once
#include "Catalog.h"
#include "Updates.h"
#include <juce_events/juce_events.h>
#include <map>
#include <memory>

namespace hub
{
// One copy of an instrument on this computer.
struct Installed
{
    juce::String id, tag, version;
    int build = -1;              // the release's build number; 0 = added from a file; -1 = the DAW folder's copy
    juce::File vst3;             // the .vst3 bundle the hub loads
    bool dawCopy = false;        // found in the DAW's VST3 folder (installed by its own installer)
    juce::Time installed;
    bool valid() const { return vst3.exists(); }
    juce::String label() const;  // "v0.1.0 · build 7"
};

// The hub's own instrument folder (Documents-like, no admin rights needed):
//   Windows: %APPDATA%\Obsidian Hub\Instruments\<id>\<release tag>\<Name>.vst3
// Every version is a folder of its own, so an update never has to overwrite a plugin that a DAW
// has open; old versions are removed when nothing holds them any more.
class Library : public juce::ChangeBroadcaster
{
public:
    Library();
    ~Library() override;

    static juce::File root();          // OBS_HUB_LIBRARY environment variable overrides it (tests)
    static juce::File dawVst3Folder(); // C:\Program Files\Common Files\VST3 (Linux: ~/.vst3)

    juce::Array<Installed> installedVersions (const Instrument&) const;   // newest first
    Installed best (const Instrument&) const;                              // newest hub copy, else the DAW copy
    Installed dawCopy (const Instrument&) const;

    // Unpacks a release zip (or copies a .vst3 bundle) into the library. Not on the audio thread.
    Installed installFrom (const juce::File& zipOrVst3, const Instrument&, const ReleaseInfo& meta, juce::String& error);
    void cleanup (const Instrument&, int keepNewest = 2);

    struct Job
    {
        enum class Kind { instrument, installer };
        Kind kind = Kind::instrument;
        juce::String key, title;
        std::atomic<float> progress { 0.0f };
        std::atomic<int> state { 0 };          // 0 running, 1 done, 2 failed
        juce::CriticalSection lock;
        juce::String message;
        Installed result;
        juce::String getMessage() const { const juce::ScopedLock sl (lock); return message; }
    };

    // Download the release zip and install it (background). key = instrument id.
    void startInstall (const Instrument&, const ReleaseInfo&);
    // Download an installer (.exe) and start it (Windows asks for permission). key = id + ":setup" or "hub".
    void startInstaller (const juce::String& key, const juce::String& title, const juce::String& url, const juce::String& sha256 = {});
    std::shared_ptr<Job> job (const juce::String& key) const;
    void forgetJob (const juce::String& key);

private:
    class Worker;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withNumberOfThreads (2) };
    mutable juce::CriticalSection lock;
    std::map<juce::String, std::shared_ptr<Job>> jobs;
};

// download url -> file, updating job.progress. false + error on failure.
// download url -> file, updating job.progress; checks the SHA-256 when the release lists one.
bool downloadFile (const juce::String& url, const juce::File& dest, Library::Job* job, juce::int64 expectedSize, juce::String& error,
                   const juce::String& sha256 = {});
juce::String readVst3Version (const juce::File& vst3);
}
