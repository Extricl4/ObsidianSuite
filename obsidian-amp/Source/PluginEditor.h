#pragma once
/*  OBSIDIAN · the window: the amp face (WebUI/index.html, built from Face/ by tools/make_ui.py) in a WebView
    (Edge WebView2 on Windows). The page shows and edits; the engine plays. One native function, "obsidianCall";
    the plugin talks back with the event "obs" (state, and parameter moves from the DAW).                       */
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"

namespace obsamp
{
class ObsidianEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ObsidianEditor (ObsidianProcessor&);
    ~ObsidianEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int kWidth = 1180, kHeight = 547;      // the page's own size: the amp head in a grey frame (it scales itself to fit)

private:
    void timerCallback() override;
    juce::var handle (const juce::String& cmd, const juce::Array<juce::var>& args);
    juce::var stateForPage();
    std::optional<juce::WebBrowserComponent::Resource> provide (const juce::String& url);
    void emit (const juce::var& payload);
    void showAudioSettings();

    ObsidianProcessor& proc;
    std::unique_ptr<juce::WebBrowserComponent> web;
    juce::String fallbackMessage;
    juce::ComponentBoundsConstrainer constrainer;
    std::vector<float> pageVals;                              // what the page shows (so only real changes are sent)
    bool pageReady = false; int stateGen = 0;
    void uiTestStep();                                        // OBSIDIAN_UITEST=<report file>: checks page <-> engine
    juce::File uiTestFile; int uiTestTick = 0; juce::StringArray uiTestLog;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ObsidianEditor)
};
} // namespace obsamp
