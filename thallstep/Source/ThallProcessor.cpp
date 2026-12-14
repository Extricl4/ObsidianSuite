#include "ThallProcessor.h"
#if ! THALL_TEST
 #include "ThallEditor.h"
#endif

namespace thall
{
static const juce::StringArray kKeys { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

juce::AudioProcessorValueTreeState::ParameterLayout ThallProcessor::layout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    StringArray names;
    for (int i = 0; i < numSounds; ++i) names.add (sound (i).name);
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 }, "Mode", StringArray { "Play", "Kit" }, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "sound", 1 }, "Sound", names, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 }, "Kit Key", kKeys, 5));
    l.add (std::make_unique<AudioParameterInt>    (ParameterID { "octave", 1 }, "Octave", -2, 2, 0));
    l.add (std::make_unique<AudioParameterBool>   (ParameterID { "gate", 1 }, "Gate", false));
    l.add (std::make_unique<AudioParameterFloat>  (ParameterID { "release", 1 }, "Release",
                                                   NormalisableRange<float> (5.0f, 2000.0f, 0.0f, 0.35f), 80.0f,
                                                   AudioParameterFloatAttributes().withLabel ("ms")));
    l.add (std::make_unique<AudioParameterBool>   (ParameterID { "mono", 1 }, "Mono", false));
    l.add (std::make_unique<AudioParameterFloat>  (ParameterID { "volume", 1 }, "Volume",
                                                   NormalisableRange<float> (-30.0f, 6.0f, 0.1f), -4.0f,
                                                   AudioParameterFloatAttributes().withLabel ("dB")));
    l.add (std::make_unique<AudioParameterFloat>  (ParameterID { "velocity", 1 }, "Velocity",
                                                   NormalisableRange<float> (0.0f, 100.0f, 1.0f), 60.0f,
                                                   AudioParameterFloatAttributes().withLabel ("%")));
    return l;
}

ThallProcessor::ThallProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "THALLSTEP", layout())
{
    pMode = apvts.getRawParameterValue ("mode");     pSound = apvts.getRawParameterValue ("sound");
    pKey = apvts.getRawParameterValue ("key");       pOct = apvts.getRawParameterValue ("octave");
    pGate = apvts.getRawParameterValue ("gate");     pRel = apvts.getRawParameterValue ("release");
    pMono = apvts.getRawParameterValue ("mono");     pVol = apvts.getRawParameterValue ("volume");
    pVel = apvts.getRawParameterValue ("velocity");
}

ThallProcessor::~ThallProcessor()
{
    for (auto& v : voices)
        if (v.active) endVoice (v);
}

bool ThallProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    auto o = l.getMainOutputChannelSet();
    return o == juce::AudioChannelSet::stereo() || o == juce::AudioChannelSet::mono();
}

BankKey ThallProcessor::wantedKey() const
{
    BankKey k;
    k.kit = pMode->load() > 0.5f;
    k.sound = juce::jlimit (0, numSounds - 1, (int) pSound->load());
    k.key = juce::jlimit (0, 11, (int) pKey->load());
    k.sr = sr;
    // only tempo sounds care about the tempo (a kit always has some)
    k.bpm = (k.kit || sound (k.sound).tempo) ? std::round (hostBpm.load() * 10.0) / 10.0 : 0.0;
    return k;
}

bool ThallProcessor::soundsReady() const
{
    auto* b = const_cast<BankMaker&> (banks).current();
    return b != nullptr && b->key == wantedKey();
}

void ThallProcessor::prepareToPlay (double rate, int)
{
    sr = rate;
    allOff (true);
    banks.makeNow (wantedKey());      // the first sound is ready before playback starts
}

void ThallProcessor::endVoice (Voice& v)
{
    if (v.bank != nullptr) v.bank->users.fetch_sub (1);
    v = Voice();
}

void ThallProcessor::releaseVoice (Voice& v, float ms)
{
    const float n = juce::jmax (1.0f, ms * 0.001f * (float) sr);
    v.envStep = juce::jmax (v.envStep, v.env / n);
    v.held = false;
    v.pedal = false;
}

void ThallProcessor::allOff (bool hard)
{
    for (auto& v : voices)
        if (v.active) { if (hard) endVoice (v); else releaseVoice (v, 8.0f); }
}

void ThallProcessor::noteOn (int note, float vel)
{
    auto* bank = banks.current();
    if (bank == nullptr || bank->key != wantedKey())
    {
        if (isNonRealtime()) { banks.makeNow (wantedKey()); bank = banks.current(); }
        else banks.request (wantedKey());
    }
    if (bank == nullptr)
        return;

    const bool kit = bank->key.kit;
    const int oct = (int) pOct->load();
    const float* data = nullptr; int len = 0; double rate = 1.0; int cat = 0;
    if (kit)
    {
        const int idx = note - kitBase;
        if (idx < 0 || idx >= numSounds) return;
        auto& b = bank->slot[(size_t) idx];
        data = b.data(); len = (int) b.size(); cat = sound (idx).cat;
    }
    else
    {
        const auto& info = sound (bank->key.sound);
        cat = info.cat;
        const int n = note + 12 * oct;
        if (info.pitched)
        {
            const int s = juce::jlimit (lowNote, highNote, n);
            auto& b = bank->slot[(size_t) s];
            data = b.data(); len = (int) b.size();
            rate = std::pow (2.0, (n - s) / 12.0);
        }
        else
        {
            auto& b = bank->slot[60];
            data = b.data(); len = (int) b.size();
            rate = std::pow (2.0, (n - 60) / 12.0);
        }
    }
    if (data == nullptr || len < 2) return;

    // choke: MONO in Play mode; basses and leads choke each other in a kit (like the beat maker)
    const bool mono = ! kit && pMono->load() > 0.5f;
    for (auto& v : voices)
        if (v.active && (mono || v.note == note || (kit && (cat == bass || cat == lead) && v.cat == cat)))
            releaseVoice (v, 6.0f);

    Voice* slot = nullptr;
    for (auto& v : voices) if (! v.active) { slot = &v; break; }
    if (slot == nullptr)
    {
        slot = &voices[0];
        for (auto& v : voices) if (v.age < slot->age) slot = &v;
        endVoice (*slot);
    }
    const float vs = pVel->load() * 0.01f;
    bank->users.fetch_add (1);
    slot->active = true;
    slot->bank = bank;
    slot->data = data; slot->len = len; slot->note = note; slot->cat = cat;
    slot->pos = 0; slot->rate = rate;
    slot->gain = (1.0f - vs) + vs * vel * vel;
    slot->env = 1.0f; slot->envStep = 0.0f;
    slot->held = true; slot->pedal = false;
    slot->gated = ! kit && pGate->load() > 0.5f;
    slot->age = ++ageCounter;
    lastNote = note;
}

void ThallProcessor::noteOff (int note)
{
    for (auto& v : voices)
        if (v.active && v.note == note && v.held)
        {
            if (! v.gated) { v.held = false; continue; }
            if (sustain) { v.held = false; v.pedal = true; continue; }
            releaseVoice (v, pRel->load());
        }
}

void ThallProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals nd;
    const int n = buffer.getNumSamples();
    buffer.clear();

    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm())
                hostBpm = juce::jlimit (40.0, 300.0, *bpm);

    if (auto* b = banks.current(); b == nullptr || b->key != wantedKey())
    {
        if (isNonRealtime()) banks.makeNow (wantedKey());
        else banks.request (wantedKey());
    }

    keyboard.processNextMidiBuffer (midi, 0, n, true);

    const float target = juce::Decibels::decibelsToGain (pVol->load());
    auto* L = buffer.getWritePointer (0);
    int pos = 0;
    auto renderTo = [&] (int end)
    {
        for (auto& v : voices)
        {
            if (! v.active) continue;
            const double r = v.rate * bend;
            for (int i = pos; i < end; ++i)
            {
                const int k = (int) v.pos;
                if (k >= v.len - 1 || v.env <= 0.0f) { endVoice (v); break; }
                const float f = (float) (v.pos - k);
                const float s = v.data[k] + f * (v.data[k + 1] - v.data[k]);
                L[i] += s * v.gain * v.env;
                v.pos += r;
                if (v.envStep > 0.0f) v.env -= v.envStep;
            }
        }
        pos = end;
    };

    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        renderTo (juce::jlimit (pos, n, meta.samplePosition));
        if (m.isNoteOn())                 noteOn (m.getNoteNumber(), m.getFloatVelocity());
        else if (m.isNoteOff())           noteOff (m.getNoteNumber());
        else if (m.isSustainPedalOn())    sustain = true;
        else if (m.isSustainPedalOff())
        {
            sustain = false;
            for (auto& v : voices) if (v.active && v.pedal) releaseVoice (v, pRel->load());
        }
        else if (m.isAllNotesOff() || m.isAllSoundOff()) allOff (m.isAllSoundOff());
        else if (m.isPitchWheel())        bend = (float) std::pow (2.0, ((m.getPitchWheelValue() - 8192) / 8192.0) * 2.0 / 12.0);
    }
    renderTo (n);

    // volume (smoothed) + a soft ceiling so stacked hits never clip hard
    for (int i = 0; i < n; ++i)
    {
        outGain += (target - outGain) * 0.002f;
        float x = L[i] * outGain;
        const float a = std::abs (x);
        if (a > 0.8f) x = std::copysign (0.8f + 0.2f * std::tanh ((a - 0.8f) / 0.2f), x);
        L[i] = std::isfinite (x) ? x : 0.0f;
    }
    for (int c = 1; c < buffer.getNumChannels(); ++c)
        buffer.copyFrom (c, 0, buffer, 0, 0, n);

    int act = 0;
    for (auto& v : voices) act += v.active ? 1 : 0;
    activeVoices = act;
}

void ThallProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto st = apvts.copyState();
    st.setProperty ("version", THALL_VERSION, nullptr);
    if (auto x = st.createXml())
        copyXmlToBinary (*x, dest);
}

void ThallProcessor::setStateInformation (const void* data, int size)
{
    if (auto x = getXmlFromBinary (data, size))
        if (x->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*x));
    banks.request (wantedKey());
}

juce::AudioProcessorEditor* ThallProcessor::createEditor()
{
   #if THALL_TEST
    return nullptr;
   #else
    return new ThallEditor (*this);
   #endif
}
}

#if ! THALL_TEST
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new thall::ThallProcessor(); }
#endif
