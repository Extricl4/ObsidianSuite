#include "PluginEditor.h"
#include "ObsidianSynthAssets.h"

namespace obs
{
static std::vector<std::byte> bytesOf (const void* data, size_t size)
{
    const auto* b = static_cast<const std::byte*> (data);
    return std::vector<std::byte> (b, b + size);
}
static juce::String mimeFor (const juce::String& path)
{
    const auto ext = path.fromLastOccurrenceOf (".", false, false).toLowerCase();
    if (ext == "html") return "text/html";
    if (ext == "js") return "text/javascript";
    if (ext == "css") return "text/css";
    if (ext == "png") return "image/png";
    if (ext == "woff2") return "font/woff2";
    if (ext == "json") return "application/json";
    return "application/octet-stream";
}
static juce::File dataFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Obsidian Synth");
}

SynthEditor::SynthEditor (SynthProcessor& p) : AudioProcessorEditor (p), proc (p)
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
                                     .withBackgroundColour (juce::Colour (0xff111113)))
       #endif
        .withNativeIntegrationEnabled()
        .withKeepPageLoadedWhenBrowserIsHidden()
        .withNativeFunction ("obsCall", [this] (const juce::Array<juce::var>& args, WBC::NativeFunctionCompletion done)
        {
            if (args.isEmpty()) { done (juce::var()); return; }
            juce::Array<juce::var> rest; for (int i = 1; i < args.size(); ++i) rest.add (args[i]);
            done (handle (args[0].toString(), rest));
        })
       #if JUCE_WEB_BROWSER_RESOURCE_PROVIDER_AVAILABLE && ! JUCE_LINUX
        .withResourceProvider ([this] (const juce::String& url) { return provide (url); })
       #endif
        ;
    for (int i = 0; i < P_COUNT; ++i) pageVals[(size_t) i] = std::numeric_limits<float>::quiet_NaN();

    if (WBC::areOptionsSupported (options))
    {
        web = std::make_unique<WBC> (options);
        addAndMakeVisible (*web);
       #if JUCE_LINUX
        // Linux (development only): the page is loaded from a temporary folder
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("obsidian-synth-ui");
        dir.createDirectory(); dir.getChildFile ("fonts").createDirectory();
        for (int i = 0; i < ObsidianSynthAssets::namedResourceListSize; ++i)
        {
            const juce::String name (ObsidianSynthAssets::originalFilenames[i]);
            if (auto r = provide (name))
                dir.getChildFile (name.endsWithIgnoreCase (".woff2") ? "fonts/" + name : name).replaceWithData (r->data.data(), r->data.size());
        }
        web->goToURL (juce::URL (dir.getChildFile ("index.html")).toString (false));
       #elif JUCE_WEB_BROWSER_RESOURCE_PROVIDER_AVAILABLE
        web->goToURL (WBC::getResourceProviderRoot());
       #endif
    }
    else
        fallbackMessage = "Obsidian Synth needs the Microsoft Edge WebView2 Runtime to show its window.\n"
                          "It is part of Windows 11; on older systems install it from\n"
                          "https://developer.microsoft.com/microsoft-edge/webview2\n\n"
                          "The sound is running normally.";

    constrainer.setFixedAspectRatio ((double) kWidth / kHeight);
    constrainer.setSizeLimits (kWidth / 2, kHeight / 2, kWidth * 2, kHeight * 2);
    setConstrainer (&constrainer);
    setResizable (true, true);
    setSize (kWidth, kHeight);
    stateGen = proc.stateGen.load();
    if (auto t = juce::SystemStats::getEnvironmentVariable ("OBS_UITEST", {}); t.isNotEmpty()) uiTestFile = juce::File (t);
    startTimerHz (30);
}

SynthEditor::~SynthEditor() { stopTimer(); web.reset(); }

void SynthEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff111113));
    if (fallbackMessage.isNotEmpty())
    {
        g.setColour (juce::Colour (0xffe9e6df)); g.setFont (juce::FontOptions (16.0f));
        g.drawFittedText (fallbackMessage, getLocalBounds().reduced (40), juce::Justification::centred, 8);
    }
}
void SynthEditor::resized() { if (web) web->setBounds (getLocalBounds()); }

void SynthEditor::emit (const juce::var& payload)
{
    if (web && pageReady) web->emitEventIfBrowserIsVisible ("obs", payload);
}

/* ------------------------------------------------------------ the page's calls */
juce::var SynthEditor::stateForPage()
{
    auto* o = new juce::DynamicObject(); auto* vals = new juce::DynamicObject();
    juce::Array<juce::var> ids;
    for (int i = 0; i < P_COUNT; ++i)
    {
        const auto* d = &paramDefs()[i];
        const float v = proc.apvts.getRawParameterValue (d->id)->load();
        vals->setProperty (d->id, v); ids.add (juce::String (d->id)); pageVals[(size_t) i] = v;
    }
    o->setProperty ("ids", ids); o->setProperty ("values", juce::var (vals));
    o->setProperty ("extras", juce::JSON::toString (proc.uiExtras, true));
    return juce::var (o);
}

juce::var SynthEditor::handle (const juce::String& cmd, const juce::Array<juce::var>& a)
{
    auto num = [&] (int i, double d = 0) { return i < a.size() && ! a[i].isVoid() ? (double) a[i] : d; };
    if (cmd == "hello") { pageReady = true; log ("window ready (" + proc.wrapperTypeName() + ")"); return stateForPage(); }
    if (cmd == "set")
    {
        const int i = paramIndex (a[0].toString()); if (i < 0) return {};
        static int sets = 0;
        if (++sets <= 25) log ("set " + a[0].toString() + " = " + juce::String (num (1)));
        proc.setParamFromUi (i, (float) num (1));
        pageVals[(size_t) i] = proc.apvts.getRawParameterValue (paramDefs()[i].id)->load();   // (as stored: no echo)
        uiSetAt[(size_t) i] = juce::Time::getMillisecondCounterHiRes();
        return {};
    }
    if (cmd == "note") { proc.uiNote ((int) num (0), num (1) > .5, (float) num (2, .9)); return {}; }
    if (cmd == "bend") { proc.setBend ((float) num (0)); return {}; }
    if (cmd == "mod") { proc.setMod ((float) num (0)); return {}; }
    if (cmd == "levelRoll") { proc.levelRoll ((float) num (0, -23.5)); return {}; }
    if (cmd == "extras") { auto v = juce::JSON::parse (a[0].toString()); if (v.isObject()) proc.uiExtras = v; return {}; }
    if (cmd == "log") { log (a[0].toString()); return {}; }
    if (cmd == "preset") { log ("preset " + juce::String ((int) num (0, -1))); proc.loadFactoryPreset ((int) num (0, -1)); return {}; }
    return {};
}

/* ------------------------------------------------------------ to the page, 30 times a second */
void SynthEditor::log (const juce::String& line)
{
    static int count = 0;
    if (++count > 200) return;                                // (a broken page can't fill the disk)
    dataFolder().createDirectory();
    auto f = dataFolder().getChildFile ("log.txt");
    if (f.getSize() > 256 * 1024) f.deleteFile();
    f.appendText (juce::Time::getCurrentTime().toString (true, true) + "  v" + juce::String (JucePlugin_VersionString) + "  " + line.substring (0, 2000) + "\n");
}

void SynthEditor::timerCallback()
{
    if (uiTestFile != juce::File()) uiTestStep();
    if (! pageReady) return;
    if (proc.stateGen.load() != stateGen)                    // a saved state was loaded (the DAW opened a project)
    {
        stateGen = proc.stateGen.load();
        log ("the DAW loaded a saved state (#" + juce::String (stateGen) + ")");
        juce::DynamicObject::Ptr o (new juce::DynamicObject()); o->setProperty ("state", stateForPage()); emit (juce::var (o.get()));
        return;
    }
    juce::DynamicObject::Ptr o (new juce::DynamicObject()), ch (new juce::DynamicObject());
    // settings the DAW moved (automation)
    // A host (Cubase) plays every change the page makes back into the plugin a little later, in order. Those late copies must
    // not go back to the page, or a knob being turned snaps back to where it was a moment ago: for 800 ms after the page
    // moved a setting, the page's own value stands.
    bool any = false;
    const double now = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < P_COUNT; ++i)
    {
        const float v = proc.apvts.getRawParameterValue (paramDefs()[i].id)->load();
        if (v == pageVals[(size_t) i]) continue;
        pageVals[(size_t) i] = v;
        if (now - uiSetAt[(size_t) i] < 800) continue;
        ch->setProperty (paramDefs()[i].id, v); any = true;
    }
    if (any) o->setProperty ("params", juce::var (ch.get()));
    // what is playing (the note display and the MIDI light)
    const auto lv = proc.live();
    const int note = lv.voices > 0 ? lv.note : -1;
    const float lvl = std::round (juce::jlimit (0.f, 1.f, lv.level * 2.f) * 20.f) / 20.f;
    const bool liveChanged = note != lastLiveNote || lv.voices != lastLiveVoices || lvl != lastLiveLevel;
    if (liveChanged)
    {
        lastLiveNote = note; lastLiveVoices = lv.voices; lastLiveLevel = lvl;
        juce::DynamicObject::Ptr l (new juce::DynamicObject());
        l->setProperty ("note", note); l->setProperty ("voices", lv.voices); l->setProperty ("src", lv.keys ? "KEYS" : "MIDI"); l->setProperty ("level", lvl);
        o->setProperty ("live", juce::var (l.get()));
    }
    bool presetChanged = false;
    if (proc.presetGen.load() != presetGen)                  // a preset picked in the DAW's own menu: the page shows its name
    {
        presetGen = proc.presetGen.load(); presetChanged = true;
        o->setProperty ("preset", proc.uiExtras["preset"]);
    }
    const float roll = proc.takeRollTrim();
    if (! std::isnan (roll)) o->setProperty ("roll", roll);
    if (any || liveChanged || presetChanged || ! std::isnan (roll)) emit (juce::var (o.get()));
}

/* ------------------------------------------------------------ a check of the whole chain (page <-> bridge <-> engine) */
void SynthEditor::uiTestStep()
{
    ++uiTestTick;
    auto js = [this] (const juce::String& label, const juce::String& code)
    {
        web->evaluateJavascript (code, [this, label] (juce::WebBrowserComponent::EvaluationResult r)
        {
            uiTestLog.add (label + ": " + (r.getResult() != nullptr ? juce::JSON::toString (*r.getResult(), true) : juce::String ("(error) ") + (r.getError() ? r.getError()->message : "")));
        });
    };
    if (uiTestTick == 30 * 6)                                  // the page has loaded
    {
        uiTestLog.add ("pageReady (hello received): " + juce::String (pageReady ? "yes" : "NO"));
        js ("page", "JSON.stringify({ kit: !!window.__sirenKit, cutoff: window.__sirenKit.S['syn.flt.cutoff'] })");
        js ("set+note", "(() => { const K = window.__sirenKit; K.set('syn.flt.cutoff', 2345, 'ui'); window.obsSynth.noteOut(60, true, .9); return 'sent'; })()");
    }
    // a host's late echo: the page turns a knob 2345 -> 3000; the host plays 2345 and then 3000 back into the plugin. The page
    // must never jump back to 2345 (that was the knobs "not working" in Cubase)
    if (uiTestTick == 30 * 7)
        js ("knob turn", "(() => { const K = window.__sirenKit; window.__jumps = []; K.onChange((id, v, from) => { if (id === 'syn.flt.cutoff' && from === 'plugin') window.__jumps.push(Math.round(v)); }); K.set('syn.flt.cutoff', 3000, 'ui'); return 'sent'; })()");
    if (uiTestTick == 30 * 7 + 9) if (auto* q = proc.apvts.getParameter ("syn.flt.cutoff")) { const float n = q->convertTo0to1 (2345.f); q->setValue (n); q->sendValueChangedMessageToListeners (n); }   // the echo, late (as the VST3 wrapper plays it)
    if (uiTestTick == 30 * 7 + 13) if (auto* q = proc.apvts.getParameter ("syn.flt.cutoff")) { const float n = q->convertTo0to1 (3000.f); q->setValue (n); q->sendValueChangedMessageToListeners (n); }
    if (uiTestTick == 30 * 7 + 20) js ("after the echo (page cutoff, jumps from the plugin)", "JSON.stringify({ cutoff: Math.round(window.__sirenKit.S['syn.flt.cutoff']), jumps: window.__jumps })");
    if (uiTestTick == 30 * 8)
    {
        const auto lv = proc.live();
        uiTestLog.add ("engine: cutoff " + juce::String (proc.apvts.getRawParameterValue ("syn.flt.cutoff")->load()) + ", voices " + juce::String (lv.voices) + ", note " + juce::String (lv.note));
        if (auto* q = proc.apvts.getParameter ("syn.flt.res")) q->setValueNotifyingHost (q->convertTo0to1 (77.f));   // as DAW automation would
        js ("note off", "(() => { window.obsSynth.noteOut(60, false); return 'sent'; })()");
    }
    if (uiTestTick == 30 * 9) js ("page after automation", "JSON.stringify({ res: window.__sirenKit.S['syn.flt.res'] })");
    if (uiTestTick == 30 * 10)                                  // a preset from the browser reaches the engine
        js ("preset", "(async () => { const w = ms => new Promise(r => setTimeout(r, ms)); const errs = []; window.addEventListener('error', e => errs.push(String(e.message)));"
                      " const pb = [...document.querySelectorAll('.sy-dev button')].find(b => b.textContent.includes('PRESETS')); if (!document.querySelector('.sy-pr')) pb.click(); await w(300);"
                      " const t = [...document.querySelectorAll('.sy-pr')]; const d = t.find(x => x.textContent.startsWith('Dark Pad')); if (!d) return 'tiles: ' + t.length; d.click(); await w(300);"
                      " const K = window.__sirenKit; return JSON.stringify({ tiles: t.length, name: K.presetName ? K.presetName() : null, cutoff: K.S['syn.flt.cutoff'], att: K.S['syn.env.a.att'], errs }); })()");
    if (uiTestTick == 30 * 12)
        uiTestLog.add ("engine after the preset: cutoff " + juce::String (proc.apvts.getRawParameterValue ("syn.flt.cutoff")->load()) + ", attack " + juce::String (proc.apvts.getRawParameterValue ("syn.env.a.att")->load())
                       + ", trim " + juce::String (proc.apvts.getRawParameterValue ("syn.trim")->load()));
    if (uiTestTick == 30 * 13)
    {
        uiTestFile.replaceWithText (uiTestLog.joinIntoString ("\n") + "\n");
        if (auto* app = juce::JUCEApplicationBase::getInstance()) app->systemRequestedQuit();
    }
}

/* ------------------------------------------------------------ the page's files (compiled in) */
std::optional<juce::WebBrowserComponent::Resource> SynthEditor::provide (const juce::String& url)
{
    auto path = url.upToFirstOccurrenceOf ("?", false, false).trimCharactersAtStart ("/");
    if (path.isEmpty()) path = "index.html";
    const auto name = path.fromLastOccurrenceOf ("/", false, false);
    juce::MemoryBlock mb; bool found = false;
    for (int i = 0; i < ObsidianSynthAssets::namedResourceListSize; ++i)
        if (juce::String (ObsidianSynthAssets::originalFilenames[i]) == name)
        {
            int size = 0;
            if (const char* d = ObsidianSynthAssets::getNamedResource (ObsidianSynthAssets::namedResourceList[i], size)) { mb.append (d, (size_t) size); found = true; }
            break;
        }
    if (! found) return std::nullopt;
    if (name == "index.html")
    {
        auto html = mb.toString();
        const juce::String inject = "<script src=\"obsidian-bridge.js\"></script>\n";
        const int at = html.lastIndexOfIgnoreCase ("</body>");
        html = at >= 0 ? html.substring (0, at) + inject + html.substring (at) : html + inject;
        const auto utf8 = html.toUTF8();
        return juce::WebBrowserComponent::Resource { bytesOf (utf8.getAddress(), utf8.sizeInBytes() - 1), "text/html" };
    }
    return juce::WebBrowserComponent::Resource { bytesOf (mb.getData(), mb.getSize()), mimeFor (name) };
}
} // namespace obs
