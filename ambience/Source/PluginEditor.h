#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"

namespace obs::amb
{
/** The window: the Ambience page (WebUI/obsidian-ambience.html) in a WebView, talking to the engine through
    one native function ("ambienceCall") and two events (WebUI/ambience-bridge.js). Resizable, keeps its shape. */
class AmbienceEditor : public juce::AudioProcessorEditor,
                       private juce::Timer,
                       private juce::AudioProcessorValueTreeState::Listener
{
public:
    explicit AmbienceEditor (AmbienceProcessor&);
    ~AmbienceEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int kWidth = 1360, kHeight = 640;

private:
    using Completion = juce::WebBrowserComponent::NativeFunctionCompletion;
    void handle (const juce::String& cmd, const juce::Array<juce::var>& args, Completion done);
    juce::var readyState();
    void timerCallback() override;
    void parameterChanged (const juce::String& id, float) override;
    std::optional<juce::WebBrowserComponent::Resource> provide (const juce::String& url);

    AmbienceProcessor& proc;
    std::unique_ptr<juce::WebBrowserComponent> web;
    juce::String fallbackMessage;
    juce::ComponentBoundsConstrainer constrainer;
    std::vector<juce::String> ids;
    std::unique_ptr<std::atomic<bool>[]> dirty;
    std::atomic<bool> anyDirty { false };
    bool pageReady = false; int setLogged = 0;
    int lastEv = -1; juce::Array<int> lastNotes; float lastAct[3] {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmbienceEditor)
};
} // namespace obs::amb
