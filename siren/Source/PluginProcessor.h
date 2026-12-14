#pragma once
/*  Obsidian Synth · the instrument: MIDI in (a DAW's piano roll, a keyboard, the on-screen KEYS), stereo out.
    - Notes are played at the exact sample they arrive on.
    - Pitch wheel (range: PITCH BEND), mod wheel (vibrato), sustain pedal (CC 64), all notes / sound off (CC 123 / 120).
    - Every setting is a host parameter (automatable); the UI's own small things (the preset's name) are saved with
      the project too.                                                                                                   */
#include <juce_audio_processors/juce_audio_processors.h>
#include "Params.h"
#include "DSP/Engine.h"
#include "DSP/Output.h"

namespace obs
{
class SynthProcessor : public juce::AudioProcessor
{
public:
    SynthProcessor();
    ~SynthProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); out.reset(); }
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Obsidian Synth"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 5.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    /** loads factory preset `index` (0-based, as the page's list): every sound setting, not the playing ones (VOICE, VOICES,
        PITCH BEND, VELOCITY, TUNING, OUTPUT) */
    void loadFactoryPreset (int index);
    std::atomic<int> presetGen { 0 };                                // bumped when a preset was loaded here (the page shows its name)
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;

    // ---------------------------------------------------------------- from the UI (message thread)
    void setParamFromUi (int index, float realValue);
    void uiNote (int note, bool on, float vel);                      // the on-screen KEYS
    void setBend (float semis) noexcept { uiBend = semis; }
    void setMod (float v) noexcept { uiMod = v; }
    void levelRoll (float targetDb) noexcept { rollTarget = targetDb; rollWant = true; }
    juce::var uiExtras;                                              // the UI's own small things (the preset's name)

    // ---------------------------------------------------------------- for the UI (any thread)
    struct Live { int note; int voices; bool keys; float level; };
    Live live() const noexcept { return { liveNote.load(), liveVoices.load(), liveKeys.load(), liveLevel.load() }; }
    /** a dice roll's level, measured: the trim to set (NaN: none yet) */
    float takeRollTrim() noexcept { return rollResult.exchange (std::numeric_limits<float>::quiet_NaN()); }
    std::atomic<int> stateGen { 0 };                                 // bumped when a saved state is loaded (the UI reloads it)
    std::atomic<int> resets { 0 };                                   // times the engine had to be reset (a NaN): for the tests

    Engine& engineForTests() noexcept { return engine; }
    juce::String wrapperTypeName() const { return juce::AudioProcessor::getWrapperTypeDescription (wrapperType); }

private:
    struct Cmd { enum Type { KeyOn, KeyOff } type; int note; float vel; };
    void runCommands();
    void handleMidi (const juce::MidiMessage& m);
    void takeSnapshot (Snapshot& s) const noexcept;
    void renderTo (float* L, float* R, int n);

    std::array<std::atomic<float>*, P_COUNT> raw {};
    Snapshot S, prevS; bool first = true;
    Engine engine;
    Output out;
    double sr = 48000;

    float uiBendLast = 0;
    std::atomic<float> uiBend { 0 }, uiMod { 0 };
    juce::AbstractFifo fifo { 512 }; std::array<Cmd, 512> cmds {};
    juce::CriticalSection pushLock;
    bool keysPlaying = false;
    int program = 0;

    std::atomic<int> liveNote { -1 }, liveVoices { 0 }; std::atomic<bool> liveKeys { false }; std::atomic<float> liveLevel { 0 };

    // a dice roll's level (synth.js levelRoll): the voice's RMS while a note is held, past its first attack
    std::atomic<bool> rollWant { false }; std::atomic<float> rollTarget { -23.5f }, rollResult { std::numeric_limits<float>::quiet_NaN() };
    bool rolling = false; double rollAcc = 0; int64_t rollN = 0, rollSkip = 0;

    std::vector<float> bl, br;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthProcessor)
};
} // namespace obs
