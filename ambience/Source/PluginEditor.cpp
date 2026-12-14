#include "PluginEditor.h"
#include "AmbienceAssets.h"

namespace obs::amb
{
namespace
{
std::vector<std::byte> bytesOf (const void* data, size_t size)
{
    const auto* b = static_cast<const std::byte*> (data);
    return std::vector<std::byte> (b, b + size);
}
juce::String mimeFor (const juce::String& name)
{
    const auto ext = name.fromLastOccurrenceOf (".", false, false).toLowerCase();
    if (ext == "html") return "text/html";
    if (ext == "js")   return "text/javascript";
    if (ext == "css")  return "text/css";
    if (ext == "png")  return "image/png";
    return "application/octet-stream";
}
/** The window's log: %APPDATA%\Obsidian Ambience\ui-log.txt (new each time the window opens).
    What the page asked for, what the engine answered, errors from the page. For finding problems
    on a PC we can't see; capped so it never grows big. */
juce::File logFile() { return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Obsidian Ambience").getChildFile ("ui-log.txt"); }
juce::CriticalSection logLock; int logLines = 0;
void uiLog (const juce::String& line, bool fresh = false)
{
    const juce::ScopedLock l (logLock);
    auto f = logFile();
    if (fresh) { f.getParentDirectory().createDirectory(); f.replaceWithText (""); logLines = 0; }
    if (++logLines > 3000) return;
    f.appendText (juce::Time::getCurrentTime().formatted ("%H:%M:%S ") + line + "\n", false, false, "\n");
}
juce::var obj (std::initializer_list<std::pair<const char*, juce::var>> items)
{
    auto* o = new juce::DynamicObject();
    for (auto& [k, v] : items) o->setProperty (k, v);
    return juce::var (o);
}
} // namespace

AmbienceEditor::AmbienceEditor (AmbienceProcessor& p)
    : AudioProcessorEditor (p), proc (p)
{
    setOpaque (true);
    for (const auto& info : paramInfos()) ids.push_back (info.id);
    dirty.reset (new std::atomic<bool>[ids.size()]);
    for (size_t i = 0; i < ids.size(); ++i) { dirty[i].store (false); proc.state().addParameterListener (ids[i], this); }

    uiLog ("Obsidian Ambience " + AmbienceProcessor::versionString() + ": window opening (" + juce::SystemStats::getOperatingSystemName()
           + ", host " + juce::PluginHostType().getHostDescription() + ")", true);
    using WBC = juce::WebBrowserComponent;
    auto options = WBC::Options{}
       #if JUCE_WINDOWS
        .withBackend (WBC::Options::Backend::webview2)      // Edge WebView2 (part of Windows 10/11)
        .withWinWebView2Options (WBC::Options::WinWebView2{}
                                    .withUserDataFolder (juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                                                             .getChildFile ("Obsidian Ambience").getChildFile ("WebView2"))
                                    .withStatusBarDisabled()
                                    .withBuiltInErrorPageDisabled()
                                    .withBackgroundColour (juce::Colour (0xff0b0b0c)))
       #endif
        .withNativeIntegrationEnabled()
        .withKeepPageLoadedWhenBrowserIsHidden()
        .withNativeFunction ("ambienceCall", [this] (const juce::Array<juce::var>& args, Completion done)
        {
            if (args.isEmpty()) { done (juce::var()); return; }
            juce::Array<juce::var> rest;
            for (int i = 1; i < args.size(); ++i) rest.add (args[i]);
           #if JUCE_LINUX
            // Linux (development only): JUCE's WebKit pipe can't carry a big answer; hand it over as a script file
            handle (args[0].toString(), rest, [done] (juce::var r)
            {
                const auto json = juce::JSON::toString (r, true);
                if (json.length() < 24000) { done (r); return; }
                static std::atomic<int> n { 0 };
                const auto name = "r" + juce::String (++n) + ".js";
                juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("obsidian-ambience-ui").getChildFile (name)
                    .replaceWithText ("window.__ambLinux=window.__ambLinux||{};window.__ambLinux['" + name + "']=" + json + ";");
                auto o = new juce::DynamicObject(); o->setProperty ("__file", name); done (juce::var (o));
            });
           #else
            handle (args[0].toString(), rest, std::move (done));
           #endif
        })
       #if JUCE_WEB_BROWSER_RESOURCE_PROVIDER_AVAILABLE && ! JUCE_LINUX
        .withResourceProvider ([this] (const juce::String& url) { return provide (url); })
       #endif
        ;

    if (WBC::areOptionsSupported (options))
    {
        uiLog ("web view supported: creating it");
        web = std::make_unique<WBC> (options);
        addAndMakeVisible (*web);
       #if JUCE_LINUX
        // Linux (development only): load the page from a temp folder (the WebKit pipe can't carry a page this big)
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("obsidian-ambience-ui");
        dir.createDirectory();
        if (auto r = provide ("obsidian-ambience.html")) dir.getChildFile ("obsidian-ambience.html").replaceWithData (r->data.data(), r->data.size());
        if (auto r = provide ("ambience-bridge.js")) dir.getChildFile ("ambience-bridge.js").replaceWithData (r->data.data(), r->data.size());
        web->goToURL (juce::URL (dir.getChildFile ("obsidian-ambience.html")).toString (false));
       #elif JUCE_WEB_BROWSER_RESOURCE_PROVIDER_AVAILABLE
        web->goToURL (WBC::getResourceProviderRoot());
       #endif
    }
    else
    {
        uiLog ("web view NOT supported (no WebView2 runtime?)");
        fallbackMessage = "Obsidian Ambience needs the Microsoft Edge WebView2 Runtime to show its window.\n"
                          "It is part of Windows 11; on older systems install it from\n"
                          "https://developer.microsoft.com/microsoft-edge/webview2\n\n"
                          "The sound is running normally.";
    }

    constrainer.setFixedAspectRatio ((double) kWidth / kHeight);
    constrainer.setSizeLimits (kWidth / 2, kHeight / 2, kWidth * 2, kHeight * 2);
    setConstrainer (&constrainer);
    setResizable (true, true);
    const int w = juce::jlimit (kWidth / 2, kWidth * 2, proc.editorWidth.load());
    setSize (w, juce::roundToInt (w * (double) kHeight / kWidth));
    startTimerHz (30);
}

AmbienceEditor::~AmbienceEditor()
{
    stopTimer();
    for (auto& id : ids) proc.state().removeParameterListener (id, this);
    web.reset();
}

void AmbienceEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff0b0b0c));
    if (fallbackMessage.isNotEmpty())
    {
        g.setColour (juce::Colour (0xffe9e6df));
        g.setFont (juce::FontOptions (15.0f));
        g.drawFittedText (fallbackMessage, getLocalBounds().reduced (30), juce::Justification::centred, 8);
    }
}

void AmbienceEditor::resized()
{
    if (web != nullptr) web->setBounds (getLocalBounds());
    proc.editorWidth.store (getWidth());
}

// ------------------------------------------------------------------------------ calls from the page
juce::var AmbienceEditor::readyState()
{
    juce::Array<juce::var> list;
    for (const auto& info : paramInfos())
        if (auto* rp = proc.state().getParameter (info.id))
        {
            const float v = rp->convertFrom0to1 (rp->getValue());
            list.add (obj ({ { "id", info.id }, { "value", v }, { "def", info.def } }));
        }
    return obj ({ { "version", AmbienceProcessor::versionString() }, { "params", list }, { "ui", proc.uiState() } });
}

void AmbienceEditor::handle (const juce::String& cmd, const juce::Array<juce::var>& args, Completion done)
{
    auto param = [this, &args] () -> juce::RangedAudioParameter* { return args.isEmpty() ? nullptr : proc.state().getParameter (args[0].toString()); };
    if (cmd == "log")        { uiLog ("page: " + (args.isEmpty() ? juce::String() : args[0].toString())); done (true); return; }
    if (cmd == "ready")      { uiLog ("page asked for its state: answering " + juce::String ((int) paramInfos().size()) + " settings"); done (readyState()); return; }
    if (cmd == "uiReady")    { uiLog ("page is connected"); pageReady = true; done (true); return; }
    if (cmd != "setParam" || ++setLogged <= 40)
        uiLog ("call " + cmd + (args.isEmpty() ? juce::String() : " " + args[0].toString()) + (args.size() > 1 ? " " + args[1].toString() : juce::String())
               + (cmd == "setParam" && param() == nullptr ? "  (unknown setting!)" : juce::String()));
    if (cmd == "setParam")
    {
        if (auto* p = param(); p != nullptr && args.size() > 1)
        {
            const float n = p->convertTo0to1 ((float) (double) args[1]);
            if (std::abs (n - p->getValue()) > 1.0e-7f) p->setValueNotifyingHost (n);
        }
        done (true); return;
    }
    if (cmd == "beginGesture") { if (auto* p = param()) p->beginChangeGesture(); done (true); return; }
    if (cmd == "endGesture")   { if (auto* p = param()) p->endChangeGesture(); done (true); return; }
    if (cmd == "setUiState")   { if (! args.isEmpty()) proc.setUiState (args[0].toString()); done (true); return; }
    done (juce::var());
}

void AmbienceEditor::parameterChanged (const juce::String& id, float)
{
    // any thread (automation runs on the audio thread): flag it; the timer sends batches
    for (size_t i = 0; i < ids.size(); ++i) if (ids[i] == id) { dirty[i].store (true); anyDirty.store (true); return; }
}

void AmbienceEditor::timerCallback()
{
    if (web == nullptr || ! pageReady) return;
    if (anyDirty.exchange (false))
    {
        auto* o = new juce::DynamicObject();
        for (size_t i = 0; i < ids.size(); ++i)
            if (dirty[i].exchange (false))
                if (auto* rp = proc.state().getParameter (ids[i])) o->setProperty (ids[i], rp->convertFrom0to1 (rp->getValue()));
        web->emitEventIfBrowserIsVisible ("amb:params", juce::var (o));
    }
    const auto notes = proc.heldNotes();
    juce::Array<juce::var> act, nl;
    for (int k = 0; k < 3; ++k) act.add (proc.activity (k));
    for (int n : notes) nl.add (n);
    web->emitEventIfBrowserIsVisible ("amb:meters", obj ({ { "act", act }, { "ev", proc.events() }, { "root", proc.droneRoot() }, { "notes", nl } }));
}

// ------------------------------------------------------------------------------ the page
std::optional<juce::WebBrowserComponent::Resource> AmbienceEditor::provide (const juce::String& url)
{
    auto path = url.upToFirstOccurrenceOf ("?", false, false).trimCharactersAtStart ("/");
    if (path.isEmpty() || path == "index.html") path = "obsidian-ambience.html";
    const auto name = path.fromLastOccurrenceOf ("/", false, false);
    juce::MemoryBlock mb;
    for (int i = 0; i < AmbienceAssets::namedResourceListSize; ++i)
        if (juce::String (AmbienceAssets::originalFilenames[i]) == name)
        {
            int size = 0;
            if (const char* d = AmbienceAssets::getNamedResource (AmbienceAssets::namedResourceList[i], size)) mb.append (d, (size_t) size);
            break;
        }
    uiLog ("page asks for " + url + (mb.isEmpty() ? "  -> not found" : "  -> " + juce::String ((int) mb.getSize()) + " bytes"));
    if (mb.isEmpty()) return std::nullopt;
    if (name == "obsidian-ambience.html")
    {
        // the page works on its own in a browser; here the bridge joins it to the engine
        auto html = mb.toString();
        const juce::String inject = "<script src=\"ambience-bridge.js\"></script>\n";
        const int at = html.lastIndexOfIgnoreCase ("</body>");
        html = at >= 0 ? html.substring (0, at) + inject + html.substring (at) : html + inject;
        const auto utf8 = html.toUTF8();
        return juce::WebBrowserComponent::Resource { bytesOf (utf8.getAddress(), utf8.sizeInBytes() - 1), "text/html" };
    }
    return juce::WebBrowserComponent::Resource { bytesOf (mb.getData(), mb.getSize()), mimeFor (name) };
}
} // namespace obs::amb
