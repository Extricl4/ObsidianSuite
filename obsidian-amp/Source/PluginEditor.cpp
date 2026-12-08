#include "PluginEditor.h"
#include "ObsidianPage.h"
#include <juce_audio_utils/juce_audio_utils.h>

namespace obsamp
{
static std::vector<std::byte> bytesOf (const void* data, size_t size)
{
    const auto* b = static_cast<const std::byte*> (data);
    return std::vector<std::byte> (b, b + size);
}
[[maybe_unused]] static juce::File dataFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("OBSIDIAN amp");
}

ObsidianEditor::ObsidianEditor (ObsidianProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    setOpaque (true);
    using WBC = juce::WebBrowserComponent;
    auto options = WBC::Options {}
       #if JUCE_WINDOWS
        .withBackend (WBC::Options::Backend::webview2)
        .withWinWebView2Options (WBC::Options::WinWebView2 {}
                                     .withUserDataFolder (dataFolder().getChildFile ("WebView2"))
                                     .withStatusBarDisabled()
                                     .withBuiltInErrorPageDisabled()
                                     .withBackgroundColour (juce::Colour (0xff3c3c3f)))
       #endif
        .withNativeIntegrationEnabled()
        .withKeepPageLoadedWhenBrowserIsHidden()
        .withNativeFunction ("obsidianCall", [this] (const juce::Array<juce::var>& args, WBC::NativeFunctionCompletion done)
        {
            if (args.isEmpty()) { done (juce::var()); return; }
            juce::Array<juce::var> rest; for (int i = 1; i < args.size(); ++i) rest.add (args[i]);
            done (handle (args[0].toString(), rest));
        })
       #if JUCE_WEB_BROWSER_RESOURCE_PROVIDER_AVAILABLE && ! JUCE_LINUX
        .withResourceProvider ([this] (const juce::String& url) { return provide (url); })
       #endif
        ;
    pageVals.assign (paramDefs().size(), std::numeric_limits<float>::quiet_NaN());

    if (WBC::areOptionsSupported (options))
    {
        web = std::make_unique<WBC> (options);
        addAndMakeVisible (*web);
       #if JUCE_LINUX
        // Linux (development only): the page is loaded from a temporary folder
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("obsidian-amp-ui");
        dir.createDirectory();
        if (auto r = provide ("index.html")) dir.getChildFile ("index.html").replaceWithData (r->data.data(), r->data.size());
        web->goToURL (juce::URL (dir.getChildFile ("index.html")).toString (false));
       #elif JUCE_WEB_BROWSER_RESOURCE_PROVIDER_AVAILABLE
        web->goToURL (WBC::getResourceProviderRoot());
       #endif
    }
    else
        fallbackMessage = "OBSIDIAN needs the Microsoft Edge WebView2 Runtime to show its window.\n"
                          "It is part of Windows 11; on older systems install it from\n"
                          "https://developer.microsoft.com/microsoft-edge/webview2\n\n"
                          "The sound is running normally.";

    constrainer.setFixedAspectRatio ((double) kWidth / kHeight);
    constrainer.setSizeLimits (kWidth * 5 / 10, kHeight * 5 / 10, kWidth * 2, kHeight * 2);
    setConstrainer (&constrainer);
    setResizable (true, true);
    setSize (kWidth, kHeight);
    stateGen = proc.stateGen.load();
    if (auto t = juce::SystemStats::getEnvironmentVariable ("OBSIDIAN_UITEST", {}); t.isNotEmpty()) uiTestFile = juce::File (t);
    startTimerHz (30);
}

ObsidianEditor::~ObsidianEditor() { stopTimer(); web.reset(); }

void ObsidianEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff3c3c3f));
    if (fallbackMessage.isNotEmpty())
    {
        g.setColour (juce::Colour (0xffd9d6de)); g.setFont (juce::FontOptions (16.0f));
        g.drawFittedText (fallbackMessage, getLocalBounds().reduced (40), juce::Justification::centred, 8);
    }
}
void ObsidianEditor::resized() { if (web) web->setBounds (getLocalBounds()); }

void ObsidianEditor::emit (const juce::var& payload)
{
    if (web && pageReady) web->emitEventIfBrowserIsVisible ("obs", payload);
}

/* ------------------------------------------------------------ the page's calls */
juce::var ObsidianEditor::stateForPage()
{
    auto* o = new juce::DynamicObject(); auto* vals = new juce::DynamicObject();
    const auto& defs = paramDefs();
    for (size_t i = 0; i < defs.size(); ++i)
    {
        const float v = proc.apvts.getRawParameterValue (defs[i].id)->load();
        vals->setProperty (defs[i].id, v); pageVals[i] = v;
    }
    o->setProperty ("params", juce::var (vals));
    o->setProperty ("app", standaloneDevices != nullptr);
    o->setProperty ("problem", proc.loadProblem);
    o->setProperty ("version", OBSIDIAN_VERSION_STRING);
    return juce::var (o);
}

juce::var ObsidianEditor::handle (const juce::String& cmd, const juce::Array<juce::var>& a)
{
    if (cmd == "hello") { pageReady = true; stateGen = proc.stateGen.load(); return stateForPage(); }
    if (cmd == "set")
    {
        if (auto* arr = a[0].getArray())
            for (int i = 0; i + 1 < arr->size(); i += 2)
            {
                const auto id = (*arr)[i].toString();
                const int idx = paramIndex (id); if (idx < 0) continue;
                const float v = (float) (double) (*arr)[i + 1];
                if (! std::isfinite (v)) continue;
                proc.setParamFromUi (id, v);
                pageVals[(size_t) idx] = proc.apvts.getRawParameterValue (id)->load();   // (as stored: no echo)
            }
        return {};
    }
    if (cmd == "begin") { if (paramIndex (a[0].toString()) >= 0) proc.beginGesture (a[0].toString()); return {}; }
    if (cmd == "end")   { if (paramIndex (a[0].toString()) >= 0) proc.endGesture (a[0].toString()); return {}; }
    if (cmd == "audioSettings") { showAudioSettings(); return {}; }
    return {};
}

void ObsidianEditor::showAudioSettings()
{
    auto* dm = standaloneDevices;
    if (dm == nullptr) return;
    auto* sel = new juce::AudioDeviceSelectorComponent (*dm, 0, 2, 0, 2, false, false, false, false);
    sel->setSize (540, 460);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (sel);
    o.dialogTitle = "OBSIDIAN  -  Audio settings";
    o.dialogBackgroundColour = juce::Colour (0xff18181a);
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.componentToCentreAround = this;
    o.launchAsync();
}

/* ------------------------------------------------------------ to the page, 30 times a second */
void ObsidianEditor::timerCallback()
{
    if (uiTestFile != juce::File()) uiTestStep();
    if (! pageReady) return;
    if (proc.stateGen.load() != stateGen)                    // a saved state was loaded (the DAW opened a project)
    {
        stateGen = proc.stateGen.load();
        juce::DynamicObject::Ptr o (new juce::DynamicObject()); o->setProperty ("state", stateForPage()); emit (juce::var (o.get()));
        return;
    }
    juce::DynamicObject::Ptr o (new juce::DynamicObject()), ch (new juce::DynamicObject());
    bool any = false;                                        // settings the DAW moved (automation)
    const auto& defs = paramDefs();
    for (size_t i = 0; i < defs.size(); ++i)
    {
        const float v = proc.apvts.getRawParameterValue (defs[i].id)->load();
        if (! (v == pageVals[i])) { pageVals[i] = v; ch->setProperty (defs[i].id, v); any = true; }
    }
    if (any) { o->setProperty ("params", juce::var (ch.get())); emit (juce::var (o.get())); }
}

/* ------------------------------------------------------------ a check of the whole chain (page <-> bridge <-> engine) */
void ObsidianEditor::uiTestStep()
{
    ++uiTestTick;
    auto js = [this] (const juce::String& label, const juce::String& code)
    {
        web->evaluateJavascript (code, [this, label] (juce::WebBrowserComponent::EvaluationResult r)
        {
            uiTestLog.add (label + ": " + (r.getResult() != nullptr ? juce::JSON::toString (*r.getResult(), true) : juce::String ("(error) ") + (r.getError() ? r.getError()->message : "")));
        });
    };
    auto val = [this] (const char* id) { return juce::String (proc.apvts.getRawParameterValue (id)->load(), 2); };
    if (uiTestTick == 30 * 5)
    {
        uiTestLog.add ("pageReady (hello received): " + juce::String (pageReady ? "yes" : "NO"));
        js ("page title", "document.title");
        js ("click HIGH/LOW", "(() => { const b = document.querySelector('[data-id=\"highlow\"]'); if (!b) return 'no switch'; b.click(); return 'clicked'; })()");
        js ("click CAPTURE", "(() => { const b = document.querySelector('[data-id=\"capture\"]'); if (!b) return 'no selector'; b.click(); return 'clicked'; })()");
        js ("click ON/OFF", "(() => { const b = document.querySelector('[data-id=\"onoff\"]'); if (!b) return 'no on/off button'; b.click(); return 'clicked'; })()");
    }
    if (uiTestTick == 30 * 6)
    {
        uiTestLog.add ("engine after clicks: highlow = " + val ("highlow") + ", capture = " + val ("capture") + ", power = " + val ("power"));
        if (auto* q = proc.apvts.getParameter ("gain")) q->setValueNotifyingHost (q->convertTo0to1 (8.f));   // as DAW automation would
        if (auto* q = proc.apvts.getParameter ("voice")) q->setValueNotifyingHost (1.f);
    }
    if (uiTestTick == 30 * 7)
    {
        js ("page after automation", "(() => { const k = document.querySelector('[data-id=\"gain\"]'); const v = document.querySelector('[data-id=\"voice\"]'); return (k ? k.getAttribute('aria-valuenow') : 'no knob') + ' / voice ' + (v ? v.getAttribute('aria-pressed') : 'none'); })()");
    }
    if (uiTestTick == 30 * 8)
    {
        uiTestFile.replaceWithText (uiTestLog.joinIntoString ("\n") + "\n");
        if (auto* app = juce::JUCEApplicationBase::getInstance()) app->systemRequestedQuit();
    }
}

/* ------------------------------------------------------------ the page (compiled in, one self-contained file) */
std::optional<juce::WebBrowserComponent::Resource> ObsidianEditor::provide (const juce::String& url)
{
    auto path = url.upToFirstOccurrenceOf ("?", false, false).trimCharactersAtStart ("/");
    if (path.isEmpty() || path == "index.html")
        return juce::WebBrowserComponent::Resource { bytesOf (ObsidianPage::index_html, (size_t) ObsidianPage::index_htmlSize), "text/html" };
    return std::nullopt;
}
} // namespace obsamp
