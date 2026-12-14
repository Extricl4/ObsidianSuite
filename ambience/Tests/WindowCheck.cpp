// =============================================================================
//  Obsidian Ambience: the window on its own (no host), for checking the page and
//  its bridge in a real JUCE WebBrowserComponent. Prints every parameter the
//  window changes ("param <id> = <value>") and the page's saved state, so a
//  script can click and drag on it (xdotool on a virtual display) and see
//  what reaches the engine.
//    WindowCheck [seconds] [window width]
// =============================================================================
#include "PluginProcessor.h"
#include <cstdio>

using namespace obs::amb;

class Watch : public juce::AudioProcessorValueTreeState::Listener
{
public:
    void parameterChanged (const juce::String& id, float v) override { std::printf ("param %s = %.3f\n", id.toRawUTF8(), v); std::fflush (stdout); }
};

/** Plays the processor like a host's audio thread would (48 kHz, 512-sample blocks). */
class FakeAudio : public juce::Thread
{
public:
    explicit FakeAudio (AmbienceProcessor& p) : juce::Thread ("audio"), proc (p) {}
    void run() override
    {
        proc.setPlayConfigDetails (0, 2, 48000.0, 512); proc.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; int k = 0;
        while (! threadShouldExit())
        {
            m.clear();
            if (k % 400 == 10) for (int n : { 52, 59, 64 }) m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 0);
            if (k % 400 == 300) for (int n : { 52, 59, 64 }) m.addEvent (juce::MidiMessage::noteOff (1, n), 0);
            proc.processBlock (b, m); ++k;
            wait (10);
        }
    }
    AmbienceProcessor& proc;
};

class App : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "WindowCheck"; }
    const juce::String getApplicationVersion() override { return "1"; }
    void initialise (const juce::String& cmd) override
    {
        proc = std::make_unique<AmbienceProcessor>();
        for (const auto& p : paramInfos()) proc->state().addParameterListener (p.id, &watch);
        const auto args = juce::StringArray::fromTokens (cmd, " ", "\"");
        proc->editorWidth.store (args.size() > 1 ? args[1].getIntValue() : 1360);
        audio = std::make_unique<FakeAudio> (*proc); audio->startThread();
        editor.reset (proc->createEditorIfNeeded());
        window = std::make_unique<juce::DocumentWindow> ("Obsidian Ambience", juce::Colours::black, 0);
        window->setUsingNativeTitleBar (false); window->setTitleBarHeight (0);
        window->setContentNonOwned (editor.get(), true);
        window->setTopLeftPosition (0, 0);
        window->setVisible (true);
        const int secs = juce::jmax (5, args.size() > 0 && args[0].getIntValue() > 0 ? args[0].getIntValue() : 60);
        juce::Timer::callAfterDelay (secs * 1000, [this] {
            std::printf ("ui state: %s\n", proc->uiState().toRawUTF8()); std::fflush (stdout);
            quit(); });
    }
    void shutdown() override
    {
        if (audio) audio->stopThread (2000);
        for (const auto& p : paramInfos()) proc->state().removeParameterListener (p.id, &watch);
        window.reset(); editor.reset(); proc.reset();
    }
private:
    Watch watch;
    std::unique_ptr<AmbienceProcessor> proc;
    std::unique_ptr<FakeAudio> audio;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    std::unique_ptr<juce::DocumentWindow> window;
};
START_JUCE_APPLICATION (App)
