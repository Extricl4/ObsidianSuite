#pragma once
#include "Library.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace hub
{
// The hub plugin: an instrument with one slot. The slot holds one of Emil's instruments
// (a real VST3 loaded from the hub's library); MIDI, transport and audio go straight through.
class HubProcessor : public juce::AudioProcessor,
                     public juce::ChangeBroadcaster,
                     private juce::AsyncUpdater
{
public:
    HubProcessor();
    ~HubProcessor() override;

    // ---- the slot (message thread only) ----
    bool loadInstrument (const juce::String& id, juce::String& error, const juce::MemoryBlock* state = nullptr);
    bool loadFile (const Instrument&, const Installed&, juce::String& error, const juce::MemoryBlock* state);
    bool reloadNewest (juce::String& error);      // same instrument, newest installed version, sound kept
    void unloadInstrument();

    juce::AudioPluginInstance* instrument() const { return inner.get(); }
    juce::String currentId() const { return current.id; }
    const Installed& currentInstall() const { return current; }
    Instrument currentInfo() const;                // empty id when nothing is loaded
    juce::String lastError() const { return loadError; }
    bool isSwapping() const { return swapping; }  // true while the window must let go of the old editor

    // the project wanted an instrument that wasn't installed: its sound is kept for when it is
    juce::String missingInstrument() const { return missingId; }
    bool loadMissing (juce::String& error);

    juce::SharedResourcePointer<UpdateService> updates;
    juce::SharedResourcePointer<Library> library;

    // ---- AudioProcessor ----
    void prepareToPlay (double, int) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Obsidian Hub"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // the editor stores its open page here so a reopened window shows the same thing
    bool showLibrary = true;

private:
    void handleAsyncUpdate() override;
    void prepareInner (juce::AudioPluginInstance&);

    juce::AudioPluginFormatManager formats;
    std::unique_ptr<juce::AudioPluginInstance> inner;
    juce::CriticalSection audioLock;   // held only while the slot pointer changes
    juce::AudioBuffer<float> scratch;
    double rate = 44100.0;
    int block = 512;
    bool prepared = false;
    bool swapping = false;

    Installed current;
    juce::String loadError;

    // state that arrived before / off the message thread
    juce::CriticalSection pendingLock;
    juce::String pendingId;
    juce::MemoryBlock pendingState;
    bool hasPending = false;
    juce::String missingId;            // project wants an instrument that isn't installed
    juce::MemoryBlock missingState;    // kept so saving the project doesn't lose its sound

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HubProcessor)
};
}
