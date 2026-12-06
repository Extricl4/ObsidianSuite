#pragma once
// =============================================================================
//  CERBERUS · the plugin: host parameters, saved state, the user's IRs, and
//  the engine (DSP/Engine.h). The window is PluginEditor (a WebView with the
//  page from WebUI/index.html, built from ui/Main.dc.html by tools/make_ui.py).
// =============================================================================
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Params.h"
#include "DSP/Engine.h"
#include "DSP/CabModel.h"
#include <array>

namespace juce { class AudioDeviceManager; }

namespace cerb
{
/** Set by the standalone app (Source/Standalone/StandaloneApp.cpp) so the window can offer audio settings. */
inline juce::AudioDeviceManager* standaloneDevices = nullptr;

class CerberusProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    CerberusProcessor();
    ~CerberusProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override             { return "CERBERUS"; }
    bool acceptsMidi() const override                        { return false; }
    bool producesMidi() const override                       { return false; }
    bool isMidiEffect() const override                       { return false; }
    double getTailLengthSeconds() const override             { return 0.5; }
    int getNumPrograms() override                            { return 1; }
    int getCurrentProgram() override                         { return 0; }
    void setCurrentProgram (int) override                    {}
    const juce::String getProgramName (int) override         { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- for the window
    juce::AudioProcessorValueTreeState apvts;
    Engine engine;
    std::atomic<int> stateGen { 0 };                         // bumps when a saved state is loaded
    juce::String uiState;                                    // the page's own small things (preset name, page)

    /** Loads a WAV (its bytes) into slot 0 (A) or 1 (B). Returns an error message, or empty on success. */
    juce::String loadUserIR (int slot, const juce::MemoryBlock& wavBytes, const juce::String& name);
    void clearUserIR (int slot);
    /** {n: name, m: details} for the page, or void when the slot plays a built-in cab. */
    juce::var userIRInfo (int slot) const;
    /** Moves a host parameter as the page asks (value in the parameter's own units). */
    void setParamFromUi (const juce::String& id, float value);
    /** Rebuilds the cab IR at once if anything that shapes it changed (the timer does this by itself). */
    void updateCab (bool force = false);
    double currentSampleRate() const                          { return curSr; }

private:
    void timerCallback() override                             { updateCab(); }
    Settings readSettings() const;
    juce::String cabKey() const;

    struct UserIR
    {
        juce::String name, meta;
        std::vector<float> data;        // mono, at `rate`
        double rate = 0;
        int gen = 0;
        std::vector<float> atSr;        // resampled to the engine's rate (cached)
        double atSrRate = 0;
    };
    const std::vector<float>* userAt (int slot);

    std::array<std::atomic<float>*, 64> raw {};
    UserIR user[2];
    juce::CriticalSection irLock;
    juce::String builtKey;
    double curSr = 48000.0; int curBlock = 512;
    bool prepared = false;
    juce::uint32 lastBuild = 0;
    juce::AudioBuffer<float> mono;
    float wL = 0.5f, wR = 0.5f;        // how the inputs are folded to mono (smart: a silent input is left out)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CerberusProcessor)
};
} // namespace cerb
