#pragma once
#include "Bank.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_basics/juce_audio_basics.h>

namespace thall
{
class ThallProcessor : public juce::AudioProcessor
{
public:
    ThallProcessor();
    ~ThallProcessor() override;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Thallstep"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboard;          // the window's keys and sound previews
    BankMaker banks;

    // for the window
    std::atomic<int> lastNote { -1 };
    std::atomic<int> activeVoices { 0 };
    std::atomic<double> hostBpm { 140.0 };
    bool soundsReady() const;
    BankKey wantedKey() const;

    static juce::AudioProcessorValueTreeState::ParameterLayout layout();

private:
    struct Voice
    {
        bool active = false;
        Bank* bank = nullptr;
        const float* data = nullptr;
        int len = 0, note = -1, cat = 0;
        double pos = 0, rate = 1;
        float gain = 1, env = 1, envStep = 0;
        bool held = false, pedal = false, gated = false;
        juce::uint32 age = 0;
    };

    void noteOn (int note, float vel);
    void noteOff (int note);
    void releaseVoice (Voice&, float ms);
    void endVoice (Voice&);
    void allOff (bool hard);

    static constexpr int maxVoices = 32;
    std::array<Voice, maxVoices> voices;
    juce::uint32 ageCounter = 0;
    double sr = 48000.0;
    bool sustain = false;
    float bend = 1.0f;
    float outGain = 1.0f;

    std::atomic<float>* pMode; std::atomic<float>* pSound; std::atomic<float>* pKey; std::atomic<float>* pOct;
    std::atomic<float>* pGate; std::atomic<float>* pRel; std::atomic<float>* pMono; std::atomic<float>* pVol; std::atomic<float>* pVel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ThallProcessor)
};
}
