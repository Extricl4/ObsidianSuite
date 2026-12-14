#pragma once
/*  Obsidian Synth · the window: the same page as the browser preview (WebUI/index.html, built by tools/make_ui.py) in a
    WebView (Edge WebView2 on Windows), with WebUI/obsidian-bridge.js added so it talks to the engine.           */
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"

namespace obs
{
class SynthEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SynthEditor (SynthProcessor&);
    ~SynthEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int kWidth = 1368, kHeight = 620;      // the page's own size (it scales itself to fit)

private:
    void timerCallback() override;
    juce::var handle (const juce::String& cmd, const juce::Array<juce::var>& args);
    juce::var stateForPage();
    std::optional<juce::WebBrowserComponent::Resource> provide (const juce::String& url);
    void emit (const juce::var& payload);

    SynthProcessor& proc;
    std::unique_ptr<juce::WebBrowserComponent> web;
    juce::String fallbackMessage;
    juce::ComponentBoundsConstrainer constrainer;
    std::array<float, P_COUNT> pageVals {};                 // what the page shows (so only real changes are sent)
    std::array<double, P_COUNT> uiSetAt {};                 // when the page last moved each setting: the host's echo of those moves isn't sent back
    bool pageReady = false; int stateGen = 0;
    int lastLiveNote = -2, lastLiveVoices = -1; float lastLiveLevel = -1; int presetGen = 0;
    void log (const juce::String& line);                   // the window's own errors, into <app data>/Obsidian Synth/log.txt
    void uiTestStep();                                     // OBS_UITEST=<report file>: drives the page and checks the bridge
    juce::File uiTestFile; int uiTestTick = 0; juce::StringArray uiTestLog;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthEditor)
};
} // namespace obs
