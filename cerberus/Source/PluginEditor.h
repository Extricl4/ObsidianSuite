#pragma once
/*  CERBERUS · the window: the page (WebUI/index.html, built from ui/Main.dc.html by tools/make_ui.py) in a WebView
    (Edge WebView2 on Windows). The page shows and edits; the engine plays. One native function, "cerberusCall";
    the plugin talks back with the event "cerb" (state, parameter moves from the DAW, meters and the spectrum).      */
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "DSP/Analyzer.h"

namespace cerb
{
class CerberusEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit CerberusEditor (CerberusProcessor&);
    ~CerberusEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int kWidth = 1140, kHeight = 800;      // the page's own size (it scales itself to fit)

private:
    void timerCallback() override;
    juce::var handle (const juce::String& cmd, const juce::Array<juce::var>& args);
    juce::var stateForPage();
    std::optional<juce::WebBrowserComponent::Resource> provide (const juce::String& url);
    void emit (const juce::var& payload);
    void showAudioSettings();

    CerberusProcessor& proc;
    std::unique_ptr<juce::WebBrowserComponent> web;
    juce::String fallbackMessage;
    juce::ComponentBoundsConstrainer constrainer;
    std::vector<float> pageVals;                              // what the page shows (so only real changes are sent)
    // a drag on the page = one gesture for the DAW (touch automation records it as one move): it opens with
    // the first value and closes 300 ms after the last one
    std::vector<juce::uint32> lastSet; std::vector<bool> gestureOpen;
    void closeGestures (bool all);
    bool pageReady = false; int stateGen = 0;
    SpectrumView spectrum;
    float inDb = -90.f, outDb = -90.f;
    void uiTestStep();                                        // CERBERUS_UITEST=<report file>: checks page <-> engine
    juce::File uiTestFile; int uiTestTick = 0; juce::StringArray uiTestLog;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CerberusEditor)
};
} // namespace cerb
