#include "PluginProcessor.h"
#if ! OBSIDIAN_NO_EDITOR
 #include "PluginEditor.h"
#endif

namespace obsamp
{
ObsidianProcessor::ObsidianProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "OBSIDIAN", createLayout())
{
    for (const auto& d : paramDefs()) raw.push_back (apvts.getRawParameterValue (d.id));
}

bool ObsidianProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void ObsidianProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    loadProblem = engine.prepare (sampleRate > 0 ? sampleRate : 48000.0, juce::jmax (32, samplesPerBlock));
    mono.setSize (1, juce::jmax (samplesPerBlock, 32), false, true, true);
    setLatencySamples (engine.latency());
    prepared = true;
}

Settings ObsidianProcessor::readSettings() const
{
    auto v = [this] (const char* id) { return raw[(size_t) paramIndex (id)]->load (std::memory_order_relaxed); };
    Settings s;
    s.gain = v ("gain"); s.bass = v ("bass"); s.mid = v ("mid"); s.treble = v ("treble");
    s.level = v ("level"); s.master = v ("master"); s.depth = v ("depth"); s.detail = v ("detail");
    s.capture = juce::jlimit (0, 4, (int) std::lround (v ("capture")));
    s.highlow = v ("highlow") > 0.5f ? 1 : 0;
    s.voice = v ("voice") > 0.5f ? 1 : 0;
    s.power = v ("power") > 0.5f;
    s.cab = v ("cab") > 0.5f;
    return s;
}

void ObsidianProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int inCh = getTotalNumInputChannels(), outCh = getTotalNumOutputChannels();
    if (! prepared || n <= 0) { buffer.clear(); return; }
    const Settings s = readSettings();
    if (mono.getNumSamples() < n) mono.setSize (1, n, false, false, true);     // (a host that sends more than it promised)
    float* m = mono.getWritePointer (0);
    // a guitar goes into input 1; with a stereo input, input 1 is the amp's input (like the jack on the front)
    if (inCh > 0 && buffer.getNumChannels() > 0) std::copy (buffer.getReadPointer (0), buffer.getReadPointer (0) + n, m);
    else std::fill (m, m + n, 0.f);
    engine.process (m, n, s);
    for (int ch = 0; ch < juce::jmin (outCh, buffer.getNumChannels()); ++ch) std::copy (m, m + n, buffer.getWritePointer (ch));
    for (int ch = outCh; ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, 0, n);
}

void ObsidianProcessor::setParamFromUi (const juce::String& id, float value)
{
    if (auto* p = apvts.getParameter (id))
    {
        const float norm = p->convertTo0to1 (value);
        if (std::abs (p->getValue() - norm) > 1.0e-6f) p->setValueNotifyingHost (norm);
    }
}
void ObsidianProcessor::beginGesture (const juce::String& id) { if (auto* p = apvts.getParameter (id)) p->beginChangeGesture(); }
void ObsidianProcessor::endGesture (const juce::String& id)   { if (auto* p = apvts.getParameter (id)) p->endChangeGesture(); }

// ------------------------------------------------------------------------- saved state
void ObsidianProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement root ("OBSIDIAN");
    root.setAttribute ("version", OBSIDIAN_VERSION_STRING);
    if (auto x = apvts.copyState().createXml()) root.addChildElement (x.release());
    copyXmlToBinary (root, dest);
}

void ObsidianProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName ("OBSIDIAN")) return;
    if (auto* st = xml->getChildByName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*st));
    ++stateGen;
}

juce::AudioProcessorEditor* ObsidianProcessor::createEditor()
{
   #if OBSIDIAN_NO_EDITOR
    return nullptr;
   #else
    return new ObsidianEditor (*this);
   #endif
}
bool ObsidianProcessor::hasEditor() const
{
   #if OBSIDIAN_NO_EDITOR
    return false;
   #else
    return true;
   #endif
}
} // namespace obsamp

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new obsamp::ObsidianProcessor(); }
