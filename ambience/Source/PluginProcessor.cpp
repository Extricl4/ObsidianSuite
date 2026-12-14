#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace obs::amb
{
namespace ad = obs::atmosdefs;

AmbienceProcessor::AmbienceProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "ObsidianAmbience", createLayout())
{
    for (int i = 0; i < ad::count; ++i) atmRaw.push_back (apvts.getRawParameterValue (ad::table()[i].id));
    keyRaw = apvts.getRawParameterValue ("syn.key"); scaleRaw = apvts.getRawParameterValue ("syn.scale"); tuneRaw = apvts.getRawParameterValue ("syn.tune");
    voiceRaw = apvts.getRawParameterValue ("amb.voice"); charRaw = apvts.getRawParameterValue ("amb.char");
    for (auto& n : shownNotes) n.store (0);
}

bool AmbienceProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void AmbienceProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    atmos.prepare (sampleRate, samplesPerBlock);
    character.prepare (sampleRate);
    output.prepare (sampleRate);
    ap.midiPlay = true;
}

// ------------------------------------------------------------------------------ MIDI
void AmbienceProcessor::handleMidi (const juce::MidiMessage& m)
{
    auto removeHeld = [this] (int note) {
        for (int i = 0; i < numHeld; ++i)
            if (held[(size_t) i].note == note) { for (int k = i; k < numHeld - 1; ++k) held[(size_t) k] = held[(size_t) k + 1]; --numHeld; return; }
    };
    if (m.isNoteOn())
    {
        const int n = m.getNoteNumber();
        removeHeld (n); sustained[(size_t) n] = false;
        if (numHeld == (int) held.size()) { for (int k = 0; k < numHeld - 1; ++k) held[(size_t) k] = held[(size_t) k + 1]; --numHeld; }
        held[(size_t) numHeld++] = { n, m.getFloatVelocity() };
        lastVel = m.getFloatVelocity(); ++serial;
    }
    else if (m.isNoteOff())
    {
        const int n = m.getNoteNumber();
        if (pedal) sustained[(size_t) n] = true;
        else removeHeld (n);
    }
    else if (m.isSustainPedalOn()) pedal = true;
    else if (m.isSustainPedalOff())
    {
        pedal = false;
        for (int n = 0; n < 128; ++n) if (sustained[(size_t) n]) { sustained[(size_t) n] = false; removeHeld (n); }
    }
    else if (m.isPitchWheel()) bendSt = (float) (m.getPitchWheelValue() - 8192) / 8192.f * 2.f;
    else if (m.isControllerOfType (1)) modWheel = (float) m.getControllerValue() / 127.f;
    else if (m.isAllNotesOff() || m.isAllSoundOff())
    {
        numHeld = 0; pedal = false; sustained.fill (false);
        if (m.isAllSoundOff()) atmos.reset();
    }
}

void AmbienceProcessor::fillParams()
{
    for (int i = 0; i < ad::count; ++i) ap.v[i] = atmRaw[(size_t) i]->load (std::memory_order_relaxed);
    ap.scale = (int) std::lround (scaleRaw->load());
    ap.tuneHz = tuneRaw->load();
    ap.voiceMode = juce::jlimit (0, 2, (int) std::lround (voiceRaw->load()));

    // the newest four keys, low to high (pressed or held by the pedal)
    const int use = juce::jmin (4, numHeld);
    int notes[4] {};
    for (int k = 0; k < use; ++k) notes[k] = held[(size_t) (numHeld - use + k)].note;
    std::sort (notes, notes + use);
    ap.midiCount = use;
    for (int k = 0; k < 4; ++k) ap.midiNotes[k] = notes[juce::jmin (k, juce::jmax (0, use - 1))];
    if (numHeld > 0) ap.midiNewest = held[(size_t) numHeld - 1].note;
    ap.noteSerial = serial; ap.midiVel = lastVel; ap.bend = bendSt; ap.mod = modWheel;

    // the key the melodic events play in: the key you play (the drone's root) when it plays MIDI, KEY otherwise
    const bool midiDrone = ap.on (ad::drnFollow);
    if (midiDrone && use > 0) lastRootPc = (ap.voiceMode == 0 ? notes[0] : ap.midiNewest) % 12;
    ap.key = midiDrone && lastRootPc >= 0 ? lastRootPc : (int) std::lround (keyRaw->load());
}

void AmbienceProcessor::renderSlice (float* l, float* r, int n)
{
    if (n <= 0) return;
    fillParams();
    atmos.process (nullptr, l, r, n, ap);
}

void AmbienceProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), chans = buffer.getNumChannels();
    buffer.clear();
    const int mode = (int) std::lround (charRaw->load());
    // in chunks through two fixed scratch buffers (no allocation, any block size, mono or stereo);
    // MIDI is applied where it happens (the engine reads its settings every 32 samples)
    auto it = midi.cbegin();
    for (int pos = 0; pos < n; )
    {
        const int end = juce::jmin (n, pos + kChunk);
        int sub = pos;
        for (; it != midi.cend() && (*it).samplePosition < end; ++it)
        {
            const int at = juce::jlimit (sub, end, (*it).samplePosition);
            renderSlice (scratchL.data() + (sub - pos), scratchR.data() + (sub - pos), at - sub); sub = at;
            handleMidi ((*it).getMessage());
        }
        renderSlice (scratchL.data() + (sub - pos), scratchR.data() + (sub - pos), end - sub);
        character.process (scratchL.data(), scratchR.data(), end - pos, mode);
        output.process (scratchL.data(), scratchR.data(), end - pos);
        if (chans >= 2) { buffer.copyFrom (0, pos, scratchL.data(), end - pos); buffer.copyFrom (1, pos, scratchR.data(), end - pos); }
        else if (chans == 1) { float* o = buffer.getWritePointer (0, pos); for (int i = 0; i < end - pos; ++i) o[i] = 0.5f * (scratchL[(size_t) i] + scratchR[(size_t) i]); }
        pos = end;
    }
    for (; it != midi.cend(); ++it) handleMidi ((*it).getMessage());     // (events past the block's end)

    // what the window shows
    const int c = juce::jmin (16, numHeld);
    int tmp[16]; for (int k = 0; k < c; ++k) tmp[k] = held[(size_t) (numHeld - c + k)].note;
    std::sort (tmp, tmp + c);
    for (int k = 0; k < c; ++k) shownNotes[(size_t) k].store (tmp[k], std::memory_order_relaxed);
    shownCount.store (c, std::memory_order_relaxed);
}

juce::Array<int> AmbienceProcessor::heldNotes() const
{
    juce::Array<int> a; const int c = shownCount.load (std::memory_order_relaxed);
    for (int k = 0; k < c; ++k) a.add (shownNotes[(size_t) k].load (std::memory_order_relaxed));
    return a;
}

// ------------------------------------------------------------------------------ state
void AmbienceProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto st = apvts.copyState();
    st.setProperty ("version", versionString(), nullptr);
    st.setProperty ("ui", uiState(), nullptr);
    st.setProperty ("editorWidth", editorWidth.load(), nullptr);
    if (auto xml = st.createXml()) copyXmlToBinary (*xml, destData);
}

void AmbienceProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto st = juce::ValueTree::fromXml (*xml);
            setUiState (st.getProperty ("ui").toString());
            if (st.hasProperty ("editorWidth")) editorWidth.store (juce::jlimit (680, 2720, (int) st.getProperty ("editorWidth")));
            apvts.replaceState (st);
        }
}

juce::AudioProcessorEditor* AmbienceProcessor::createEditor() { return new AmbienceEditor (*this); }
} // namespace obs::amb

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new obs::amb::AmbienceProcessor(); }
