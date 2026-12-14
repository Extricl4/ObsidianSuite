#include "PluginProcessor.h"
#if ! OBS_NO_EDITOR
 #include "PluginEditor.h"
#endif

namespace obs
{
SynthProcessor::SynthProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "OBSIDIAN_SYNTH", makeLayout())
{
    for (int i = 0; i < P_COUNT; ++i) raw[(size_t) i] = apvts.getRawParameterValue (paramDefs()[i].id);
    uiExtras = juce::var (new juce::DynamicObject());
    Wavetables::build();                       // (here, not on the audio thread)
    takeSnapshot (S); prevS = S;
}

bool SynthProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto o = layouts.getMainOutputChannelSet();
    return o == juce::AudioChannelSet::stereo() || o == juce::AudioChannelSet::mono();
}

void SynthProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate > 1000 ? sampleRate : 48000;
    engine.prepare (sr);
    out.prepare (sr);
    const size_t cap = (size_t) juce::jlimit (256, 8192, samplesPerBlock);
    bl.assign (cap, 0.f); br.assign (cap, 0.f);
    first = true; rolling = false;
}

void SynthProcessor::takeSnapshot (Snapshot& s) const noexcept
{
    for (int i = 0; i < P_COUNT; ++i)
    {
        const float v = raw[(size_t) i]->load (std::memory_order_relaxed);
        s.v[(size_t) i] = std::isfinite (v) ? v : (float) paramDefs()[i].def;      // (a host could send anything)
    }
}

/* ------------------------------------------------------------------ the on-screen KEYS (lock-free into the audio thread) */
void SynthProcessor::uiNote (int note, bool on, float vel)
{
    const juce::ScopedLock l (pushLock);
    int s1, n1, s2, n2; fifo.prepareToWrite (1, s1, n1, s2, n2);
    const Cmd c { on ? Cmd::KeyOn : Cmd::KeyOff, juce::jlimit (0, 127, note), juce::jlimit (0.f, 1.f, vel) };
    if (n1 > 0) cmds[(size_t) s1] = c; else if (n2 > 0) cmds[(size_t) s2] = c; else return;
    fifo.finishedWrite (1);
}

void SynthProcessor::runCommands()
{
    const int ready = fifo.getNumReady();
    if (ready == 0) return;
    int s1, n1, s2, n2; fifo.prepareToRead (ready, s1, n1, s2, n2);
    auto run = [this] (const Cmd& c)
    {
        if (c.type == Cmd::KeyOn) { engine.noteOn (c.note, std::max (.05f, c.vel), S); keysPlaying = true; }
        else engine.noteOff (c.note, S);
    };
    for (int i = 0; i < n1; ++i) run (cmds[(size_t) (s1 + i)]);
    for (int i = 0; i < n2; ++i) run (cmds[(size_t) (s2 + i)]);
    fifo.finishedRead (n1 + n2);
}

void SynthProcessor::setParamFromUi (int index, float realValue)
{
    if (index < 0 || index >= P_COUNT || ! std::isfinite (realValue)) return;
    if (auto* p = apvts.getParameter (paramDefs()[index].id))
    {
        const float n = p->convertTo0to1 (realValue);
        if (std::abs (p->getValue() - n) > 1e-7f) { p->beginChangeGesture(); p->setValueNotifyingHost (n); p->endChangeGesture(); }
    }
}

/* ------------------------------------------------------------------ MIDI */
void SynthProcessor::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn()) { engine.noteOn (m.getNoteNumber(), m.getFloatVelocity(), S); keysPlaying = false; }
    else if (m.isNoteOff()) engine.noteOff (m.getNoteNumber(), S);
    else if (m.isPitchWheel()) engine.setPitchWheel ((float) ((m.getPitchWheelValue() - 8192) / 8192.0));
    else if (m.isController())
    {
        const int cc = m.getControllerNumber(), v = m.getControllerValue();
        if (cc == 1) engine.setModWheel (v / 127.f);
        else if (cc == 64) engine.sustainPedal (v >= 64, S);
        else if (cc == 120) engine.allSoundOff();
        else if (cc == 123 || cc == 121) { engine.allNotesOff (S); if (cc == 121) { engine.setPitchWheel (0); engine.setModWheel (0); } }
    }
    else if (m.isAllNotesOff()) engine.allNotesOff (S);
    else if (m.isAllSoundOff()) engine.allSoundOff();
}

/* ------------------------------------------------------------------ sound */
void SynthProcessor::renderTo (float* L, float* R, int n)
{
    std::fill (L, L + n, 0.f); std::fill (R, R + n, 0.f);
    engine.render (S, L, R, n);
    // a dice roll's level: the voice (before the output stage) while a key holds it, past the first attack
    if (rolling && engine.anyGate())
    {
        for (int s = 0; s < n; ++s)
        {
            if (rollSkip > 0) { --rollSkip; continue; }
            const double m = (L[s] + R[s]) * .5; rollAcc += m * m; ++rollN;
        }
        if (rollN > (int64_t) (sr * .62))
        {
            const double g = dbToGain (S[P_level] + S[P_trim]);
            const double db = 20 * std::log10 (std::sqrt (rollAcc / (double) rollN) / g + 1e-9);
            rolling = false;
            if (db > -90) rollResult = (float) juce::jlimit (-12.0, 12.0, std::round (2 * (rollTarget.load() - db)) / 2);
        }
    }
    float pk = 0;
    for (int s = 0; s < n; ++s) pk = std::max (pk, std::max (std::abs (L[s]), std::abs (R[s])));
    if (! out.process (S[P_fx_width], L, R, n)) { engine.reset(); ++resets; }
    liveLevel = std::max (pk, liveLevel.load() * .9f);
}

void SynthProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), nch = buffer.getNumChannels();
    if (bl.empty()) { buffer.clear(); return; }                  // (not prepared)

    takeSnapshot (S);
    if (first) { prevS = S; first = false; }
    else if (S.v != prevS.v) { engine.paramsChanged (S, prevS); prevS = S; }
    if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) if (auto b = pos->getBpm()) if (*b > 20 && *b < 999) engine.setBpm (*b);
    const float ub = uiBend.load(), um = uiMod.load();
    engine.setUiWheels (ub, um);
    runCommands();
    if (rollWant.exchange (false)) { rolling = true; rollAcc = 0; rollN = 0; rollSkip = (int64_t) (sr * .18); }

    // render up to each MIDI event, play it at its exact sample, go on (in pieces no longer than the scratch buffers)
    const int cap = (int) bl.size();
    int pos = 0;
    auto renderUpTo = [&] (int end)
    {
        while (pos < end)
        {
            const int len = std::min (cap, end - pos);
            renderTo (bl.data(), br.data(), len);
            if (nch >= 2) { buffer.copyFrom (0, pos, bl.data(), len); buffer.copyFrom (1, pos, br.data(), len); }
            else if (nch == 1) { float* d = buffer.getWritePointer (0, pos); for (int s = 0; s < len; ++s) d[s] = (bl[(size_t) s] + br[(size_t) s]) * .5f; }
            pos += len;
        }
    };
    for (const auto meta : midi)
    {
        renderUpTo (juce::jlimit (0, n, meta.samplePosition));
        handleMidi (meta.getMessage());
    }
    renderUpTo (n);
    for (int c = 2; c < nch; ++c) buffer.clear (c, 0, n);

    liveVoices = engine.activeVoices(); liveNote = engine.lastNote(); liveKeys = keysPlaying;
}

/* ------------------------------------------------------------------ the factory presets (tools/gen_presets.py) */
namespace
{
struct FactoryPreset { const char* name; const char* cat; float v[P_COUNT]; };
const FactoryPreset kFactory[] = {
#include "FactoryPresets.inc"
};
constexpr int kNumFactory = (int) (sizeof (kFactory) / sizeof (kFactory[0]));
bool isPlayingSetting (int i) { return i == P_vmode || i == P_poly || i == P_bendr || i == P_dyn || i == P_tune || i == P_level; }
}

void SynthProcessor::loadFactoryPreset (int index)
{
    if (index < 0 || index >= kNumFactory) return;
    program = index;
    const auto& fp = kFactory[index];
    for (int i = 0; i < P_COUNT; ++i)
    {
        if (isPlayingSetting (i)) continue;
        if (auto* p = apvts.getParameter (paramDefs()[i].id))
        {
            const float n = p->convertTo0to1 (fp.v[i]);
            if (std::abs (p->getValue() - n) > 1e-7f) p->setValueNotifyingHost (n);
        }
    }
    if (auto* o = uiExtras.getDynamicObject())
    {
        juce::Array<juce::var> pr; pr.add (juce::String::fromUTF8 (fp.name)); pr.add (index);
        o->setProperty ("preset", pr);
    }
    ++presetGen;
}

/* ------------------------------------------------------------------ state: every setting and the UI's extras */
void SynthProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto st = apvts.copyState();
    st.removeChild (st.getChildWithName ("UIX"), nullptr);
    juce::ValueTree u ("UIX"); u.setProperty ("json", juce::JSON::toString (uiExtras, true), nullptr); st.appendChild (u, nullptr);
    st.setProperty ("version", 1, nullptr);
    if (auto xml = st.createXml()) copyXmlToBinary (*xml, dest);
}

void SynthProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;
    auto st = juce::ValueTree::fromXml (*xml);
    if (! st.hasType (apvts.state.getType())) return;
    auto u = st.getChildWithName ("UIX");
    if (u.isValid()) { auto v = juce::JSON::parse (u["json"].toString()); if (v.isObject()) uiExtras = v; }
    st.removeChild (u, nullptr);
    apvts.replaceState (st);
    ++stateGen;
}

juce::AudioProcessorEditor* SynthProcessor::createEditor()
{
   #if OBS_NO_EDITOR
    return nullptr;
   #else
    return new SynthEditor (*this);
   #endif
}
} // namespace obs

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new obs::SynthProcessor(); }
