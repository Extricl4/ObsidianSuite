#include "PluginEditor.h"
#include "CerberusAssets.h"
#include <juce_audio_utils/juce_audio_utils.h>

namespace cerb
{
static std::vector<std::byte> bytesOf (const void* data, size_t size)
{
    const auto* b = static_cast<const std::byte*> (data);
    return std::vector<std::byte> (b, b + size);
}
[[maybe_unused]] static juce::File dataFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("CERBERUS");
}
static float roundTo (float v, float step) { return std::round (v / step) * step; }

CerberusEditor::CerberusEditor (CerberusProcessor& p) : AudioProcessorEditor (p), proc (p)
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
                                     .withBackgroundColour (juce::Colour (0xff161519)))
       #endif
        .withNativeIntegrationEnabled()
        .withKeepPageLoadedWhenBrowserIsHidden()
        .withNativeFunction ("cerberusCall", [this] (const juce::Array<juce::var>& args, WBC::NativeFunctionCompletion done)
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
    lastSet.assign (paramDefs().size(), 0); gestureOpen.assign (paramDefs().size(), false);

    if (WBC::areOptionsSupported (options))
    {
        web = std::make_unique<WBC> (options);
        addAndMakeVisible (*web);
       #if JUCE_LINUX
        // Linux (development only): the page is loaded from a temporary folder
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cerberus-ui");
        dir.createDirectory();
        if (auto r = provide ("index.html")) dir.getChildFile ("index.html").replaceWithData (r->data.data(), r->data.size());
        web->goToURL (juce::URL (dir.getChildFile ("index.html")).toString (false));
       #elif JUCE_WEB_BROWSER_RESOURCE_PROVIDER_AVAILABLE
        web->goToURL (WBC::getResourceProviderRoot());
       #endif
    }
    else
        fallbackMessage = "CERBERUS needs the Microsoft Edge WebView2 Runtime to show its window.\n"
                          "It is part of Windows 11; on older systems install it from\n"
                          "https://developer.microsoft.com/microsoft-edge/webview2\n\n"
                          "The sound is running normally.";

    constrainer.setFixedAspectRatio ((double) kWidth / kHeight);
    constrainer.setSizeLimits (kWidth * 6 / 10, kHeight * 6 / 10, kWidth * 2, kHeight * 2);
    setConstrainer (&constrainer);
    setResizable (true, true);
    setSize (kWidth, kHeight);
    stateGen = proc.stateGen.load();
    if (auto t = juce::SystemStats::getEnvironmentVariable ("CERBERUS_UITEST", {}); t.isNotEmpty()) uiTestFile = juce::File (t);
    startTimerHz (30);
}

CerberusEditor::~CerberusEditor() { stopTimer(); closeGestures (true); web.reset(); }

void CerberusEditor::closeGestures (bool all)
{
    const auto now = juce::Time::getMillisecondCounter();
    const auto& defs = paramDefs();
    for (size_t i = 0; i < defs.size(); ++i)
        if (gestureOpen[i] && (all || now - lastSet[i] > 300))
        {
            if (auto* p = proc.apvts.getParameter (defs[i].id)) p->endChangeGesture();
            gestureOpen[i] = false;
        }
}

void CerberusEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff161519));
    if (fallbackMessage.isNotEmpty())
    {
        g.setColour (juce::Colour (0xffece9f2)); g.setFont (juce::FontOptions (16.0f));
        g.drawFittedText (fallbackMessage, getLocalBounds().reduced (40), juce::Justification::centred, 8);
    }
}
void CerberusEditor::resized() { if (web) web->setBounds (getLocalBounds()); }

void CerberusEditor::emit (const juce::var& payload)
{
    if (web && pageReady) web->emitEventIfBrowserIsVisible ("cerb", payload);
}

/* ------------------------------------------------------------ the page's calls */
juce::var CerberusEditor::stateForPage()
{
    auto* o = new juce::DynamicObject(); auto* vals = new juce::DynamicObject();
    const auto& defs = paramDefs();
    for (size_t i = 0; i < defs.size(); ++i)
    {
        const float v = proc.apvts.getRawParameterValue (defs[i].id)->load();
        vals->setProperty (defs[i].id, v); pageVals[i] = v;
    }
    o->setProperty ("params", juce::var (vals));
    o->setProperty ("uA", proc.userIRInfo (0));
    o->setProperty ("uB", proc.userIRInfo (1));
    o->setProperty ("app", standaloneDevices != nullptr);
    o->setProperty ("ui", proc.getUiState());
    return juce::var (o);
}

juce::var CerberusEditor::handle (const juce::String& cmd, const juce::Array<juce::var>& a)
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
                if (! gestureOpen[(size_t) idx])
                    if (auto* prm = proc.apvts.getParameter (id)) { prm->beginChangeGesture(); gestureOpen[(size_t) idx] = true; }
                lastSet[(size_t) idx] = juce::Time::getMillisecondCounter();
                proc.setParamFromUi (id, v, false);
                pageVals[(size_t) idx] = proc.apvts.getRawParameterValue (id)->load();   // (as stored: no echo)
            }
        return {};
    }
    if (cmd == "clearIR") { proc.clearUserIR (a[0].toString() == "B" ? 1 : 0); return {}; }
    if (cmd == "loadIR")
    {
        const int slot = a[0].toString() == "B" ? 1 : 0;
        juce::MemoryBlock mb;
        auto* o = new juce::DynamicObject();
        juce::String err;
        if (! mb.fromBase64Encoding (a[2].toString()) || mb.getSize() == 0) err = "Could not read that file";
        else err = proc.loadUserIR (slot, mb, a[1].toString());
        o->setProperty ("ok", err.isEmpty());
        if (err.isEmpty())
        {
            const auto info = proc.userIRInfo (slot);
            o->setProperty ("name", info["n"]); o->setProperty ("meta", info["m"]);
        }
        else o->setProperty ("error", err);
        return juce::var (o);
    }
    if (cmd == "ui") { proc.setUiState (a[0].toString().substring (0, 4000)); return {}; }
    if (cmd == "libIR")
    {
        const int slot = a[0].toString() == "B" ? 1 : 0;
        auto* o = new juce::DynamicObject();
        const auto err = proc.loadLibraryIR (slot, a[1].toString());
        o->setProperty ("ok", err.isEmpty());
        if (err.isEmpty()) { const auto info = proc.userIRInfo (slot); o->setProperty ("name", info["n"]); o->setProperty ("meta", info["m"]); }
        else o->setProperty ("error", err);
        return juce::var (o);
    }
    if (cmd == "audioSettings") { showAudioSettings(); return {}; }
    return {};
}

void CerberusEditor::showAudioSettings()
{
    auto* dm = standaloneDevices;
    if (dm == nullptr) return;
    auto* sel = new juce::AudioDeviceSelectorComponent (*dm, 0, 2, 0, 2, false, false, false, false);
    sel->setSize (540, 460);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (sel);
    o.dialogTitle = "CERBERUS  -  Audio settings";
    o.dialogBackgroundColour = juce::Colour (0xff1f1e22);
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.componentToCentreAround = this;
    o.launchAsync();
}

/* ------------------------------------------------------------ to the page, 30 times a second */
void CerberusEditor::timerCallback()
{
    if (uiTestFile != juce::File()) uiTestStep();
    closeGestures (false);
    if (! pageReady) return;
    if (proc.stateGen.load() != stateGen)                    // a saved state was loaded (the DAW opened a project)
    {
        stateGen = proc.stateGen.load();
        juce::DynamicObject::Ptr o (new juce::DynamicObject()); o->setProperty ("state", stateForPage()); emit (juce::var (o.get()));
        return;
    }
    juce::DynamicObject::Ptr o (new juce::DynamicObject()), ch (new juce::DynamicObject()), mt (new juce::DynamicObject());
    // settings the DAW moved (automation)
    bool any = false;
    const auto& defs = paramDefs();
    for (size_t i = 0; i < defs.size(); ++i)
    {
        const float v = proc.apvts.getRawParameterValue (defs[i].id)->load();
        if (! (v == pageVals[i])) { pageVals[i] = v; ch->setProperty (defs[i].id, v); any = true; }
    }
    if (any) o->setProperty ("params", juce::var (ch.get()));

    // meters and the spectrum
    auto dbOf = [] (float pk) { return pk > 1.0e-6f ? 20.f * std::log10 (pk) : -120.f; };
    inDb  = std::max (dbOf (proc.engine.takeInPeak()),  inDb  - 1.5f);
    outDb = std::max (dbOf (proc.engine.takeOutPeak()), outDb - 1.5f);
    mt->setProperty ("inL", roundTo (inDb, 0.1f));
    mt->setProperty ("outL", roundTo (outDb, 0.1f));
    mt->setProperty ("outR", roundTo (outDb, 0.1f));
    mt->setProperty ("gr", roundTo (juce::jlimit (0.f, 1.f, proc.engine.gainReductionDb() / 12.f), 0.01f));
    const auto& lv = spectrum.update (proc.engine.tap, proc.currentSampleRate());
    juce::Array<juce::var> spec;
    spec.ensureStorageAllocated ((int) lv.size());
    for (float v : lv) spec.add (roundTo (juce::jlimit (-140.f, 20.f, v), 0.1f));
    mt->setProperty ("spec", spec);
    o->setProperty ("meters", juce::var (mt.get()));
    emit (juce::var (o.get()));
}

/* ------------------------------------------------------------ a check of the whole chain (page <-> bridge <-> engine) */
void CerberusEditor::uiTestStep()
{
    ++uiTestTick;
    auto js = [this] (const juce::String& label, const juce::String& code)
    {
        web->evaluateJavascript (code, [this, label] (juce::WebBrowserComponent::EvaluationResult r)
        {
            uiTestLog.add (label + ": " + (r.getResult() != nullptr ? juce::JSON::toString (*r.getResult(), true) : juce::String ("(error) ") + (r.getError() ? r.getError()->message : "")));
        });
    };
    if (uiTestTick == 30 * 5)
    {
        uiTestLog.add ("pageReady (hello received): " + juce::String (pageReady ? "yes" : "NO"));
        js ("page", "(() => { const b = document.querySelector('button[aria-label^=\"MID DRIVE\"]'); return b ? b.getAttribute('aria-label') : 'no knob'; })()");
        js ("switch low off", "(() => { const b = document.querySelector('button[aria-label=\"LOW COMPRESSION on/off\"]'); if (!b) return 'no switch'; b.click(); return 'clicked'; })()");
    }
    if (uiTestTick == 30 * 6)
    {
        uiTestLog.add ("engine: on_low = " + juce::String (proc.apvts.getRawParameterValue ("on_low")->load()));
        if (auto* q = proc.apvts.getParameter ("mDrv")) q->setValueNotifyingHost (q->convertTo0to1 (77.f));   // as DAW automation would
    }
    if (uiTestTick == 30 * 7)
    {
        js ("page after automation", "(() => { const b = document.querySelector('button[aria-label^=\"MID DRIVE\"]'); return b ? b.getAttribute('aria-label') : 'no knob'; })()");
        uiTestLog.add ("meters sent: in " + juce::String (inDb, 1) + " dB");
    }
    if (uiTestTick == 30 * 8)
    {
        uiTestFile.replaceWithText (uiTestLog.joinIntoString ("\n") + "\n");
        if (auto* app = juce::JUCEApplicationBase::getInstance()) app->systemRequestedQuit();
    }
}

/* ------------------------------------------------------------ the page (compiled in, one self-contained file) */
std::optional<juce::WebBrowserComponent::Resource> CerberusEditor::provide (const juce::String& url)
{
    auto path = url.upToFirstOccurrenceOf ("?", false, false).trimCharactersAtStart ("/");
    if (path.isEmpty() || path == "index.html")
        return juce::WebBrowserComponent::Resource { bytesOf (CerberusAssets::index_html, (size_t) CerberusAssets::index_htmlSize), "text/html" };
    return std::nullopt;
}
} // namespace cerb
