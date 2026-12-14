#include "Library.h"
#include <juce_cryptography/juce_cryptography.h>

namespace hub
{
juce::String Installed::label() const
{
    const auto sep = juce::String::fromUTF8 (" \xc2\xb7 ");
    juce::String s;
    if (version.isNotEmpty()) s << "v" << version;
    if (build > 0)            s << (s.isEmpty() ? juce::String() : sep) << "build " << build;
    if (build == 0)           s << (s.isEmpty() ? juce::String() : sep) << "from file";
    if (dawCopy)              s << (s.isEmpty() ? juce::String() : sep) << "DAW folder";
    return s;
}

juce::File Library::root()
{
    auto env = juce::SystemStats::getEnvironmentVariable ("OBS_HUB_LIBRARY", {});
    if (env.isNotEmpty())
        return juce::File (env);
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("Obsidian Hub").getChildFile ("Instruments");
}

juce::File Library::dawVst3Folder()
{
   #if JUCE_WINDOWS
    return juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory).getChildFile ("Common Files").getChildFile ("VST3");
   #elif JUCE_MAC
    return juce::File ("/Library/Audio/Plug-Ins/VST3");
   #else
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".vst3");
   #endif
}

juce::String readVst3Version (const juce::File& vst3)
{
    auto info = vst3.getChildFile ("Contents").getChildFile ("Resources").getChildFile ("moduleinfo.json");
    if (! info.existsAsFile())
        return {};
    auto text = info.loadFileAsString();
    auto i = text.indexOf ("\"Version\"");
    if (i < 0) return {};
    auto rest = text.substring (i + 9).fromFirstOccurrenceOf ("\"", false, false);
    return rest.upToFirstOccurrenceOf ("\"", false, false).trim();
}

Library::Library()
{
    // left-overs of updates that couldn't be removed earlier (a DAW still had them open)
    for (auto& d : root().findChildFiles (juce::File::findDirectories, true, ".trash-*"))
        d.deleteRecursively();
    for (auto& d : root().findChildFiles (juce::File::findDirectories, true, ".incoming-*"))
        d.deleteRecursively();
}

Library::~Library()
{
    pool.removeAllJobs (true, 30000);
}

static juce::File findVst3In (const juce::File& folder, const juce::String& wanted)
{
    if (folder.getFileName().equalsIgnoreCase (wanted) && folder.exists())
        return folder;
    auto all = folder.findChildFiles (juce::File::findFilesAndDirectories, true, "*.vst3");
    for (auto& f : all)
        if (f.getFileName().equalsIgnoreCase (wanted))
            return f;
    // newest JUCE bundles are folders; skip the inner binary (Contents/x86_64-win/<Name>.vst3)
    for (auto& f : all)
        if (! f.getFullPathName().contains ("Contents"))
            return f;
    return {};
}

juce::Array<Installed> Library::installedVersions (const Instrument& ins) const
{
    juce::Array<Installed> out;
    auto dir = root().getChildFile (ins.id);
    for (auto& d : dir.findChildFiles (juce::File::findDirectories, false))
    {
        if (d.getFileName().startsWith ("."))
            continue;
        auto meta = juce::JSON::parse (d.getChildFile ("hub.json"));
        auto vst3 = d.getChildFile (ins.vst3Name);
        if (! vst3.exists() || ! meta.isObject())
            continue;
        Installed i;
        i.id = ins.id;
        i.tag = meta["tag"].toString();
        i.version = meta["version"].toString();
        i.build = (int) meta["build"];
        i.installed = juce::Time ((juce::int64) meta["installed"]);
        i.vst3 = vst3;
        out.add (i);
    }
    std::sort (out.begin(), out.end(), [] (const Installed& a, const Installed& b)
    {
        if (a.build != b.build) return a.build > b.build;
        return a.installed > b.installed;
    });
    return out;
}

Installed Library::dawCopy (const Instrument& ins) const
{
    Installed i;
    auto f = dawVst3Folder().getChildFile (ins.vst3Name);
    if (f.exists())
    {
        i.id = ins.id;
        i.vst3 = f;
        i.dawCopy = true;
        i.build = -1;
        i.version = readVst3Version (f);
    }
    return i;
}

Installed Library::best (const Instrument& ins) const
{
    auto v = installedVersions (ins);
    if (! v.isEmpty())
        return v.getReference (0);
    return dawCopy (ins);
}

Installed Library::installFrom (const juce::File& src, const Instrument& ins, const ReleaseInfo& meta, juce::String& error)
{
    auto dir = root().getChildFile (ins.id);
    auto incoming = dir.getChildFile (".incoming-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
    if (! incoming.createDirectory())
    {
        error = "Can't write to " + dir.getFullPathName();
        return {};
    }

    juce::File found;
    if (src.hasFileExtension ("zip"))
    {
        juce::ZipFile zip (src);
        if (zip.getNumEntries() == 0)
        {
            error = "The download isn't a zip file";
            incoming.deleteRecursively();
            return {};
        }
        auto r = zip.uncompressTo (incoming, true);
        if (r.failed())
        {
            error = "Couldn't unpack: " + r.getErrorMessage();
            incoming.deleteRecursively();
            return {};
        }
        found = findVst3In (incoming, ins.vst3Name);
    }
    else if (src.hasFileExtension ("vst3") && src.exists())
    {
        auto dst = incoming.getChildFile (ins.vst3Name);
        bool ok = src.isDirectory() ? src.copyDirectoryTo (dst) : src.copyFileTo (dst);
        if (ok) found = dst;
    }

    if (! found.exists())
    {
        error = "No " + ins.vst3Name + " inside";
        incoming.deleteRecursively();
        return {};
    }

    auto tag = meta.tag.isNotEmpty() ? meta.tag : "file-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");
    auto dest = dir.getChildFile (juce::File::createLegalFileName (tag));
    if (dest.exists())
    {
        // the same version again (repair): move the old one away if nothing holds it
        auto trash = dir.getChildFile (".trash-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
        if (dest.moveFileTo (trash))
            trash.deleteRecursively();
        else
            dest = dir.getChildFile (dest.getFileName() + "-" + juce::String (juce::Time::currentTimeMillis() % 100000));
    }
    if (! dest.createDirectory() || ! found.moveFileTo (dest.getChildFile (ins.vst3Name)))
    {
        error = "Couldn't move the instrument into the library";
        incoming.deleteRecursively();
        return {};
    }
    incoming.deleteRecursively();

    Installed i;
    i.id = ins.id;
    i.tag = tag;
    i.build = meta.tag.isNotEmpty() ? meta.build : 0;
    i.version = meta.version.isNotEmpty() ? meta.version : readVst3Version (dest.getChildFile (ins.vst3Name));
    i.installed = juce::Time::getCurrentTime();
    i.vst3 = dest.getChildFile (ins.vst3Name);

    auto* obj = new juce::DynamicObject();
    obj->setProperty ("id", i.id);
    obj->setProperty ("tag", i.tag);
    obj->setProperty ("build", i.build);
    obj->setProperty ("version", i.version);
    obj->setProperty ("title", meta.title);
    obj->setProperty ("installed", i.installed.toMilliseconds());
    dest.getChildFile ("hub.json").replaceWithText (juce::JSON::toString (juce::var (obj)));

    cleanup (ins);
    return i;
}

void Library::cleanup (const Instrument& ins, int keep)
{
    auto v = installedVersions (ins);
    for (int k = keep; k < v.size(); ++k)
    {
        auto folder = v.getReference (k).vst3.getParentDirectory();
        auto trash = folder.getSiblingFile (".trash-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
        // a version that a DAW still has open can't be renamed on Windows: it stays until next time
        if (folder.moveFileTo (trash))
            trash.deleteRecursively();
    }
}

bool downloadFile (const juce::String& url, const juce::File& dest, Library::Job* job, juce::int64 expected, juce::String& error,
                   const juce::String& sha256)
{
    if (! trustedUrl (url) && ! url.startsWith ("file:"))
    {
        error = "Refused a download from outside the ObsidianSuite releases";
        return false;
    }
    int status = 0;
    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withExtraHeaders ("User-Agent: ObsidianHub/" OBS_HUB_VERSION)
                    .withConnectionTimeoutMs (20000)
                    .withNumRedirectsToFollow (8)
                    .withStatusCode (&status);
    auto in = juce::URL (url).createInputStream (opts);
    if (in == nullptr || (status != 0 && (status < 200 || status >= 300)))
    {
        error = in == nullptr ? juce::String ("Couldn't reach GitHub (offline?)") : "Download failed (" + juce::String (status) + ")";
        return false;
    }
    dest.deleteFile();
    juce::FileOutputStream out (dest);
    if (! out.openedOk())
    {
        error = "Can't write " + dest.getFullPathName();
        return false;
    }
    auto total = in->getTotalLength() > 0 ? in->getTotalLength() : expected;
    juce::HeapBlock<char> buf (1 << 16);
    juce::int64 done = 0;
    for (;;)
    {
        if (juce::Thread::currentThreadShouldExit())
        {
            error = "Cancelled";
            return false;
        }
        auto n = in->read (buf, 1 << 16);
        if (n <= 0)
            break;
        if (! out.write (buf, (size_t) n))
        {
            error = "Disk full?";
            return false;
        }
        done += n;
        if (job != nullptr && total > 0)
            job->progress = (float) juce::jlimit (0.0, 1.0, (double) done / (double) total);
    }
    out.flush();
    if (done == 0 || (total > 0 && done < total))
    {
        error = "The download stopped early";
        return false;
    }
    if (sha256.isNotEmpty())
    {
        juce::FileInputStream in2 (dest);
        if (juce::SHA256 (in2).toHexString().toLowerCase() != sha256.toLowerCase())
        {
            dest.deleteFile();
            error = "The download is damaged (checksum doesn't match). Try again.";
            return false;
        }
    }
    return true;
}

class Library::Worker : public juce::ThreadPoolJob
{
public:
    Worker (Library& l, std::shared_ptr<Job> j, std::function<void (Job&)> fn)
        : juce::ThreadPoolJob ("hub job"), lib (l), job (std::move (j)), work (std::move (fn)) {}

    JobStatus runJob() override
    {
        work (*job);
        lib.sendChangeMessage();
        return jobHasFinished;
    }

private:
    Library& lib;
    std::shared_ptr<Job> job;
    std::function<void (Job&)> work;
};

static void finish (Library::Job& j, bool ok, const juce::String& msg)
{
    { const juce::ScopedLock sl (j.lock); j.message = msg; }
    j.progress = ok ? 1.0f : j.progress.load();
    j.state = ok ? 1 : 2;
}

void Library::startInstall (const Instrument& ins, const ReleaseInfo& rel)
{
    auto j = std::make_shared<Job>();
    j->kind = Job::Kind::instrument;
    j->key = ins.id;
    j->title = ins.name;
    j->message = "Downloading...";
    {
        const juce::ScopedLock sl (lock);
        if (auto it = jobs.find (ins.id); it != jobs.end() && it->second->state == 0)
            return;   // already running
        jobs[ins.id] = j;
    }
    sendChangeMessage();

    pool.addJob (new Worker (*this, j, [this, ins, rel] (Job& job)
    {
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory)
                       .getChildFile ("ObsidianHub-" + ins.id + "-" + rel.tag + ".zip");
        juce::String err;
        if (! downloadFile (rel.zipUrl, tmp, &job, rel.zipSize, err, rel.zipSha))
            return finish (job, false, err);
        { const juce::ScopedLock sl (job.lock); job.message = "Installing..."; }
        auto r = installFrom (tmp, ins, rel, err);
        tmp.deleteFile();
        if (! r.valid())
            return finish (job, false, err);
        job.result = r;
        finish (job, true, "Installed " + r.label());
    }), true);
}

void Library::startInstaller (const juce::String& key, const juce::String& title, const juce::String& url, const juce::String& sha256)
{
    auto j = std::make_shared<Job>();
    j->kind = Job::Kind::installer;
    j->key = key;
    j->title = title;
    j->message = "Downloading installer...";
    {
        const juce::ScopedLock sl (lock);
        if (auto it = jobs.find (key); it != jobs.end() && it->second->state == 0)
            return;
        jobs[key] = j;
    }
    sendChangeMessage();

    pool.addJob (new Worker (*this, j, [url, sha256] (Job& job)
    {
        auto name = url.fromLastOccurrenceOf ("/", false, false);
        auto exe = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("ObsidianHub").getChildFile (name);
        exe.getParentDirectory().createDirectory();
        juce::String err;
        if (! downloadFile (url, exe, &job, 0, err, sha256))
            return finish (job, false, err);
       #if JUCE_WINDOWS
        if (! exe.startAsProcess())
            return finish (job, false, "Couldn't start the installer");
        finish (job, true, "Installer started. Windows asks for permission; close the DAW if it asks.");
       #else
        finish (job, true, "Downloaded " + exe.getFullPathName() + " (installers run on Windows)");
       #endif
    }), true);
}

std::shared_ptr<Library::Job> Library::job (const juce::String& key) const
{
    const juce::ScopedLock sl (lock);
    auto it = jobs.find (key);
    return it == jobs.end() ? nullptr : it->second;
}

void Library::forgetJob (const juce::String& key)
{
    const juce::ScopedLock sl (lock);
    jobs.erase (key);
}
}
