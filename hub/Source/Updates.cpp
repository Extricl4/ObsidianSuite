#include "Updates.h"

namespace hub
{
juce::String versionFromTitle (const juce::String& title)
{
    // first token that looks like 1.2.3
    for (auto& t : juce::StringArray::fromTokens (title, " ()", ""))
        if (t.containsOnly ("0123456789.") && t.contains (".") && t.substring (0, 1).containsOnly ("0123456789"))
            return t;
    return {};
}

bool trustedUrl (const juce::String& url)
{
    return url.startsWith ("https://github.com/" + juce::String (kRepo) + "/releases/download/");
}

static juce::StringPairArray shaBlock (const juce::String& body)
{
    juce::StringPairArray sha;
    auto at = body.indexOf ("<!-- hub");
    if (at < 0) return sha;
    auto block = body.substring (at + 8).upToFirstOccurrenceOf ("-->", false, false);
    for (auto line : juce::StringArray::fromLines (block.replace ("\r\n", "\n")))
    {
        line = line.trim();
        if (! line.startsWithIgnoreCase ("sha256:")) continue;
        auto v = line.fromFirstOccurrenceOf (":", false, false).trim();
        auto name = v.upToLastOccurrenceOf (" ", false, false).trim();
        auto hex = v.fromLastOccurrenceOf (" ", false, false).trim().toLowerCase();
        if (name.isNotEmpty() && hex.length() == 64 && hex.containsOnly ("0123456789abcdef")) sha.set (name, hex);
    }
    return sha;
}

std::map<juce::String, ReleaseInfo> parseReleases (const juce::String& json, const juce::StringArray& prefixes)
{
    std::map<juce::String, ReleaseInfo> best;
    auto v = juce::JSON::parse (json);
    auto* arr = v.getArray();
    if (arr == nullptr)
        return best;

    for (auto& r : *arr)
    {
        if ((bool) r["draft"])
            continue;
        auto tag = r["tag_name"].toString();
        for (auto& p : prefixes)
        {
            if (! tag.startsWith (p))
                continue;
            auto rest = tag.substring (p.length());
            if (rest.isEmpty() || ! rest.containsOnly ("0123456789"))
                continue;

            ReleaseInfo info;
            info.tag = tag;
            info.build = rest.getIntValue();
            info.title = r["name"].toString();
            info.version = versionFromTitle (info.title);
            info.published = r["published_at"].toString();
            auto sha = shaBlock (r["body"].toString());
            if (auto* assets = r["assets"].getArray())
                for (auto& a : *assets)
                {
                    auto name = a["name"].toString();
                    auto url = a["browser_download_url"].toString();
                    if (! trustedUrl (url)) continue;
                    if (name.endsWithIgnoreCase ("-Windows-VST3.zip"))
                        { info.zipUrl = url; info.zipSize = (juce::int64) a["size"]; info.zipSha = sha[name]; }
                    else if (name.endsWithIgnoreCase ("-Setup.exe"))
                        { info.setupUrl = url; info.setupSize = (juce::int64) a["size"]; info.setupSha = sha[name]; }
                }
            if (! info.valid())
                continue;
            auto it = best.find (p);
            if (it == best.end() || it->second.build < info.build)
                best[p] = info;
        }
    }
    return best;
}

juce::String httpGet (const juce::String& url, juce::String& error, int timeoutMs)
{
    int status = 0;
    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withExtraHeaders ("User-Agent: ObsidianHub/" OBS_HUB_VERSION "\r\nAccept: application/vnd.github+json")
                    .withConnectionTimeoutMs (timeoutMs)
                    .withNumRedirectsToFollow (5)
                    .withStatusCode (&status);
    auto stream = juce::URL (url).createInputStream (opts);
    if (stream == nullptr)
    {
        error = "Couldn't reach GitHub (offline?)";
        return {};
    }
    auto text = stream->readEntireStreamAsString();
    if (status != 0 && (status < 200 || status >= 300))
    {
        error = status == 403 ? "GitHub says: too many checks, try again in an hour"
                              : "GitHub answered " + juce::String (status);
        return {};
    }
    return text;
}

UpdateService::UpdateService() : juce::Thread ("Obsidian Hub updates")
{
    cat = builtInCatalog();
}

UpdateService::~UpdateService()
{
    stopThread (20000);
}

void UpdateService::checkNow()
{
    {
        const juce::ScopedLock sl (lock);
        if (st == State::checking)
            return;
        st = State::checking;
    }
    sendChangeMessage();
    if (isThreadRunning())
        stopThread (2000);
    startThread();
}

void UpdateService::checkIfStale (int maxAgeMinutes)
{
    bool need;
    {
        const juce::ScopedLock sl (lock);
        need = st != State::checking
            && (lastCheck == juce::Time() || (juce::Time::getCurrentTime() - lastCheck).inMinutes() >= maxAgeMinutes);
    }
    if (need)
        checkNow();
}

void UpdateService::run()
{
    juce::String err;

    // 1. the catalog (new instruments appear without a hub update); keep the built-in one if this fails
    juce::String catErr;
    auto catJson = httpGet (kCatalogUrl, catErr, 10000);
    auto newCat = parseCatalog (catJson);
    if (threadShouldExit())
        return;

    // 2. the release list
    auto relJson = httpGet (kReleasesUrl, err);
    if (threadShouldExit())
        return;

    juce::StringArray prefixes { kHubTag };
    {
        const juce::ScopedLock sl (lock);
        if (! newCat.isEmpty())
            cat = newCat;
        for (auto& i : cat)
            prefixes.addIfNotAlreadyThere (i.tagPrefix);
    }

    auto rel = parseReleases (relJson, prefixes);
    {
        const juce::ScopedLock sl (lock);
        if (relJson.isEmpty())
        {
            st = State::failed;
            error = err;
        }
        else
        {
            releases = std::move (rel);
            st = State::done;
            error = {};
            lastCheck = juce::Time::getCurrentTime();
        }
    }
    sendChangeMessage();
}

void UpdateService::setReleasesForTest (const juce::String& json)
{
    juce::StringArray prefixes { kHubTag };
    for (auto& i : cat)
        prefixes.add (i.tagPrefix);
    const juce::ScopedLock sl (lock);
    releases = parseReleases (json, prefixes);
    st = State::done;
    lastCheck = juce::Time::getCurrentTime();
}

UpdateService::State UpdateService::state() const { const juce::ScopedLock sl (lock); return st; }

juce::String UpdateService::statusText() const
{
    const juce::ScopedLock sl (lock);
    switch (st)
    {
        case State::checking: return "Checking for updates...";
        case State::failed:   return error.isNotEmpty() ? error : "Couldn't check for updates";
        case State::done:     return "Checked " + lastCheck.formatted ("%H:%M");
        case State::idle:     break;
    }
    return {};
}

juce::Array<Instrument> UpdateService::catalog() const { const juce::ScopedLock sl (lock); return cat; }

ReleaseInfo UpdateService::releaseFor (const juce::String& p) const
{
    const juce::ScopedLock sl (lock);
    auto it = releases.find (p);
    return it == releases.end() ? ReleaseInfo() : it->second;
}
}
