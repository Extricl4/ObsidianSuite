#pragma once
// =============================================================================
//  OBSIDIAN · the plugin: host parameters (Params.h), saved state and the
//  engine (DSP/Engine.h). The window is PluginEditor: a WebView showing the amp
//  face from WebUI/index.html (built from Face/ by tools/make_ui.py).
// =============================================================================
#include <juce_audio_processors/juce_audio_processors.h>
#include "Params.h"
#include "DSP/Engine.h"

namespace juce { class AudioDeviceManager; }

namespace obsamp
{
/** Set by the standalone app (Source/Standalone/StandaloneApp.cpp) so the window can offer audio settings. */
inline juce::AudioDeviceManager* standaloneDevices = nullptr;

class ObsidianProcessor : public juce::AudioProcessor
{
public:
    ObsidianProcessor();
    ~ObsidianProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override             { return "OBSIDIAN"; }
    bool acceptsMidi() const override                        { return false; }
    bool producesMidi() const override                       { return false; }
    bool isMidiEffect() const override                       { return false; }
    double getTailLengthSeconds() const override             { return 0.25; }
    int getNumPrograms() override                            { return 1; }
    int getCurrentProgram() override                         { return 0; }
    void setCurrentProgram (int) override                    {}
    const juce::String getProgramName (int) override         { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    Settings readSettings() const;
    /** Moves a host parameter as the page asks (value in the parameter's own units: knobs 0..10, choices 0..n-1, 0/1). */
    void setParamFromUi (const juce::String& id, float value);
    void beginGesture (const juce::String& id);
    void endGesture (const juce::String& id);

    juce::AudioProcessorValueTreeState apvts;
    Engine engine;
    std::atomic<int> stateGen { 0 };                         // bumps when a saved state is loaded
    juce::String loadProblem;                                // what didn't load (shown in the window), empty when all is well

private:
    std::vector<std::atomic<float>*> raw;
    juce::AudioBuffer<float> mono;
    bool prepared = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ObsidianProcessor)
};
} // namespace obsamp
