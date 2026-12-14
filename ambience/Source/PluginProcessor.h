#pragma once
// =============================================================================
//  Obsidian Ambience: AETHER (noise, drones, events and space from Obsidian
//  Amp Suite) as its own VST3 instrument. MIDI plays the drone (VOICE: poly,
//  mono, legato; velocity, pitch bend, mod wheel, sustain pedal); the bed and
//  the events play on their own; CHARACTER colours the output.
// =============================================================================
#include <juce_audio_processors/juce_audio_processors.h>
#include "DSP/Atmos.h"
#include "AmbienceParams.h"
#include "Character.h"
#include "OutputStage.h"
#include <array>
#include <atomic>

namespace obs::amb
{
class AmbienceProcessor : public juce::AudioProcessor
{
public:
    AmbienceProcessor();
    ~AmbienceProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                       { return true; }

    const juce::String getName() const override           { return "Obsidian Ambience"; }
    bool acceptsMidi() const override                     { return true; }
    bool producesMidi() const override                    { return false; }
    bool isMidiEffect() const override                    { return false; }
    double getTailLengthSeconds() const override          { return 12.0; }

    int getNumPrograms() override                         { return 1; }
    int getCurrentProgram() override                      { return 0; }
    void setCurrentProgram (int) override                 {}
    const juce::String getProgramName (int) override      { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& state()           { return apvts; }

    // ---- for the window (any thread reads, the audio thread writes)
    float activity (int layer) const                      { return atmos.activity (layer); }
    int   events() const                                  { return atmos.events(); }
    float droneRoot() const                               { return atmos.droneRoot(); }
    /** The keys held now (pressed or held by the pedal), low to high, up to 16. */
    juce::Array<int> heldNotes() const;
    /** Page state the window keeps with the project (the scene's name, the mood...): a JSON string. */
    juce::String uiState() const                          { const juce::ScopedLock l (uiLock); return uiStateJson; }
    void setUiState (const juce::String& s)               { const juce::ScopedLock l (uiLock); uiStateJson = s; }
    /** The window's width (it keeps its shape), kept with the project. */
    std::atomic<int> editorWidth { 1088 };

    /** For tests: render without a host. */
    static juce::String versionString()                   { return OBS_AMBIENCE_VERSION; }

private:
    void handleMidi (const juce::MidiMessage& m);
    void fillParams();
    void renderSlice (float* l, float* r, int n);

    juce::AudioProcessorValueTreeState apvts;
    std::vector<std::atomic<float>*> atmRaw;                 // in AtmosDefs order
    std::atomic<float>* keyRaw = nullptr; std::atomic<float>* scaleRaw = nullptr; std::atomic<float>* tuneRaw = nullptr;
    std::atomic<float>* voiceRaw = nullptr; std::atomic<float>* charRaw = nullptr;

    static constexpr int kChunk = 512;
    std::array<float, kChunk> scratchL {}, scratchR {};
    obs::dsp::Atmos atmos;
    obs::dsp::AtmosParams ap;
    Character character;
    OutputStage output;

    // MIDI
    struct Held { int note; float vel; };
    std::array<Held, 32> held {}; int numHeld = 0;           // keys down, in the order pressed
    std::array<bool, 128> sustained {};                      // let go while the pedal is down
    bool pedal = false;
    int serial = 0, lastRootPc = -1;
    float bendSt = 0.f, modWheel = 0.f, lastVel = 0.8f;
    std::array<std::atomic<int>, 16> shownNotes; std::atomic<int> shownCount { 0 };

    juce::CriticalSection uiLock; juce::String uiStateJson;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmbienceProcessor)
};
} // namespace obs::amb
