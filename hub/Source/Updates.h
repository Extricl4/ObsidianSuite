#pragma once
#include "Catalog.h"
#include <juce_events/juce_events.h>
#include <map>

namespace hub
{
// The newest GitHub release of one instrument (or of the hub itself).
struct ReleaseInfo
{
    juce::String tag, title, version, published;
    int build = 0;
    juce::String zipUrl, setupUrl;     // "...-Windows-VST3.zip" and "...-Setup.exe"
    juce::int64 zipSize = 0, setupSize = 0;
    juce::String zipSha, setupSha;     // from the release notes' "<!-- hub ... -->" block
    bool valid() const { return tag.isNotEmpty() && (zipUrl.isNotEmpty() || setupUrl.isNotEmpty()); }
};

// Picks the newest release for every tag prefix from GitHub's release list (JSON).
std::map<juce::String, ReleaseInfo> parseReleases (const juce::String& json, const juce::StringArray& tagPrefixes);
// "Obsidian Synth 0.1.0 (build 7)" -> "0.1.0"
juce::String versionFromTitle (const juce::String& title);
// only files from this repo's own releases are downloaded
bool trustedUrl (const juce::String& url);

// Asks GitHub (on a background thread) what the newest catalog and releases are.
// One shared instance per DAW process; every hub window listens to it.
class UpdateService : public juce::ChangeBroadcaster, private juce::Thread
{
public:
    UpdateService();
    ~UpdateService() override;

    enum class State { idle, checking, done, failed };

    void checkNow();                       // safe to call often: ignored while a check runs
    void checkIfStale (int maxAgeMinutes); // check once per session / when old

    State state() const;
    juce::String statusText() const;
    juce::Array<Instrument> catalog() const;
    ReleaseInfo releaseFor (const juce::String& tagPrefix) const;
    ReleaseInfo hubRelease() const { return releaseFor (kHubTag); }

    // tests: feed a release list without the network
    void setReleasesForTest (const juce::String& json);

private:
    void run() override;

    mutable juce::CriticalSection lock;
    State st = State::idle;
    juce::String error;
    juce::Time lastCheck;
    juce::Array<Instrument> cat;
    std::map<juce::String, ReleaseInfo> releases;
};

// HTTP GET with the headers GitHub wants. Empty string + error on failure.
juce::String httpGet (const juce::String& url, juce::String& error, int timeoutMs = 15000);
}
