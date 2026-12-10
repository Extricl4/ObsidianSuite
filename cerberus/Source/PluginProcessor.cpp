#include "PluginProcessor.h"
#if ! CERBERUS_NO_EDITOR
 #include "PluginEditor.h"
#endif

namespace cerb
{
namespace
{
enum P_ { P_in, P_gate, P_out, P_lCmp, P_lX, P_lLvl, P_mDrv, P_mLvl, P_hDrv, P_hX, P_hLvl,
          P_eHP, P_e250, P_e500, P_e1k, P_e1k5, P_eLP, P_irBl, P_mDist, P_irA, P_irB, P_mic, P_posX, P_posY,
          P_on_gate, P_on_low, P_on_mid, P_on_high, P_on_eq, P_on_cab, P_mTyp, P_hTyp, P_trans, P_COUNT };
} // namespace

CerberusProcessor::CerberusProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "CERBERUS", createLayout())
{
    jassert ((int) paramDefs().size() == P_COUNT);
    for (size_t i = 0; i < paramDefs().size(); ++i)
        raw[i] = apvts.getRawParameterValue (paramDefs()[i].id);
    startTimerHz (20);
}

CerberusProcessor::~CerberusProcessor() { stopTimer(); }

bool CerberusProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void CerberusProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    curSr = sampleRate > 0 ? sampleRate : 48000.0;
    curBlock = juce::jmax (32, samplesPerBlock);
    {
        // the cab first: the engine's prepare() then starts with it in place (a bounce has its cab from the
        // very first sample instead of fading it in). The lock also keeps the timer's cab rebuild from
        // reaching the convolution while it is being prepared.
        const juce::ScopedLock sl (irLock);
        builtKey = cabKey(); lastBuild = juce::Time::getMillisecondCounter();
        engine.setImpulse (buildCab(), curSr);
        engine.prepare (curSr, curBlock);
    }
    mono.setSize (1, juce::jmax (curBlock, 4096), false, true, true);
    setLatencySamples (engine.latencyFor (readSettings()));        // (with TRANSPOSE on, its latency too)
    needReset.store (false);
    prepared = true;
}

Settings CerberusProcessor::readSettings() const
{
    auto v = [this] (int i) { return raw[(size_t) i]->load (std::memory_order_relaxed); };
    auto b = [&v] (int i) { return v (i) > 0.5f; };
    Settings s;
    s.in = v (P_in); s.gate = v (P_gate); s.out = v (P_out); s.gateOn = b (P_on_gate);
    s.lCmp = v (P_lCmp); s.lX = v (P_lX); s.lLvl = v (P_lLvl); s.lowOn = b (P_on_low);
    s.mDrv = v (P_mDrv); s.mLvl = v (P_mLvl); s.midOn = b (P_on_mid);
    s.hDrv = v (P_hDrv); s.hX = v (P_hX); s.hLvl = v (P_hLvl); s.highOn = b (P_on_high);
    s.eHP = v (P_eHP); s.e250 = v (P_e250); s.e500 = v (P_e500); s.e1k = v (P_e1k); s.e1k5 = v (P_e1k5); s.eLP = v (P_eLP);
    s.eqOn = b (P_on_eq); s.cabOn = b (P_on_cab);
    s.mTyp = (int) std::lround (v (P_mTyp)); s.hTyp = (int) std::lround (v (P_hTyp)); s.trans = v (P_trans);
    return s;
}

void CerberusProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int inCh = getTotalNumInputChannels(), outCh = getTotalNumOutputChannels();
    if (! prepared || n <= 0) { buffer.clear(); return; }
    if (needReset.exchange (false)) engine.reset();
    const Settings s = readSettings();
    float* m = mono.getWritePointer (0);
    const int cap = mono.getNumSamples();

    for (int done = 0; done < n; )
    {
        const int len = std::min (cap, n - done);
        // fold the input to mono; an input that is (nearly) silent next to the other is left out,
        // so a bass on input 2 of a two-input interface isn't 6 dB quieter
        if (inCh <= 0) std::fill (m, m + len, 0.f);
        else if (inCh == 1 || buffer.getNumChannels() < 2) std::copy (buffer.getReadPointer (0, done), buffer.getReadPointer (0, done) + len, m);
        else
        {
            const float* l = buffer.getReadPointer (0, done);
            const float* r = buffer.getReadPointer (1, done);
            double el = 0, er = 0;
            for (int i = 0; i < len; ++i) { el += (double) l[i] * l[i]; er += (double) r[i] * r[i]; }
            // decide only while something is really playing (above about -60 dBFS): between notes, or with
            // only hum on the inputs, keep the last choice, so the next note's attack isn't faded in
            if (el + er > 1.0e-6 * len)
            {
                if (er < el * 1.0e-3)      { foldL = 1.f; foldR = 0.f; }
                else if (el < er * 1.0e-3) { foldL = 0.f; foldR = 1.f; }
                else                       { foldL = 0.5f; foldR = 0.5f; }
            }
            const float tl = foldL, tr = foldR;
            const float k = 1.f - std::exp (-1.f / (0.005f * (float) curSr));
            for (int i = 0; i < len; ++i)
            {
                wL += (tl - wL) * k; wR += (tr - wR) * k;
                m[i] = l[i] * wL + r[i] * wR;
            }
        }
        engine.process (m, len, s);
        for (int ch = 0; ch < outCh; ++ch)
            if (ch < buffer.getNumChannels()) std::copy (m, m + len, buffer.getWritePointer (ch, done));
        done += len;
    }
    for (int ch = outCh; ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, 0, n);
    if (engine.latency() != getLatencySamples()) setLatencySamples (engine.latency());   // TRANSPOSE switched on/off
}

// ------------------------------------------------------------------------- the cab
juce::String CerberusProcessor::cabKey() const
{
    auto v = [this] (int i) { return raw[(size_t) i]->load(); };
    juce::String k;
    k << (int) v (P_irA) << '|' << (int) v (P_irB) << '|' << juce::String (v (P_irBl), 2) << '|' << (int) v (P_mic)
      << '|' << juce::String (v (P_posX), 3) << '|' << juce::String (v (P_posY), 3) << '|' << juce::String (v (P_mDist), 1)
      << '|' << user[0].gen << '|' << user[1].gen << '|' << curSr;
    return k;
}

const std::vector<float>* CerberusProcessor::userAt (int slot)
{
    auto& u = user[slot];
    if (u.data.empty() || u.rate <= 0) return nullptr;
    if (std::abs (u.rate - curSr) < 0.5) return &u.data;
    if (u.atSrRate != curSr || u.atSr.empty())
    {
        u.atSr = cab::resample (u.data, u.rate, curSr);            // band-limited: no folded-back hiss
        u.atSrRate = curSr;
    }
    return &u.atSr;
}

juce::AudioBuffer<float> CerberusProcessor::buildCab()
{
    auto v = [this] (int i) { return raw[(size_t) i]->load(); };
    cab::Spec sp;
    sp.irA = (int) v (P_irA); sp.irB = (int) v (P_irB); sp.blend = v (P_irBl) * 0.01f; sp.mic = (int) v (P_mic);
    sp.posX = v (P_posX); sp.posY = v (P_posY); sp.dist = v (P_mDist) * 0.01f;
    sp.userA = userAt (0); sp.userB = userAt (1);
    auto ir = cab::build (sp, curSr);
    tailSecs.store (0.2 + (double) ir.getNumSamples() / curSr);
    return ir;
}

void CerberusProcessor::updateCab (bool force)
{
    if (! prepared) return;
    const juce::ScopedLock sl (irLock);
    const auto key = cabKey();
    if (! force && key == builtKey) return;
    const auto now = juce::Time::getMillisecondCounter();
    if (! force && now - lastBuild < 90) return;                  // while a knob moves: ~10 rebuilds a second
    lastBuild = now;
    builtKey = key;
    engine.setImpulse (buildCab(), curSr);
}

juce::File CerberusProcessor::irLibrary()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("CERBERUS").getChildFile ("IRs");
}

juce::File CerberusProcessor::irLibraryFile (const juce::String& name)
{
    auto safe = juce::File::createLegalFileName (name.trim()).substring (0, 60).trim();
    if (safe.isEmpty()) safe = "IR";
    return irLibrary().getChildFile (safe + ".wav");
}

juce::String CerberusProcessor::loadLibraryIR (int slot, const juce::String& name)
{
    const auto f = irLibraryFile (name);
    juce::MemoryBlock mb;
    if (! f.existsAsFile() || ! f.loadFileAsData (mb)) return "\"" + name + "\" isn't in the IR library any more";
    return loadUserIR (slot, mb, name, false);
}

juce::String CerberusProcessor::loadUserIR (int slot, const juce::MemoryBlock& wavBytes, const juce::String& name, bool keepCopy)
{
    if (slot < 0 || slot > 1) return "Unknown slot";
    if (wavBytes.getSize() < 44) return "That file is empty";
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (new juce::MemoryInputStream (wavBytes, false), true));
    if (reader == nullptr) return "Not a WAV file I can read";
    if (reader->sampleRate < 8000 || reader->sampleRate > 384000) return "Unusual sample rate";
    const auto len = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 2.0));
    if (len < 8) return "The IR is too short";
    const int chans = (int) juce::jlimit (1u, 8u, reader->numChannels);
    juce::AudioBuffer<float> buf (chans, len);
    if (! reader->read (&buf, 0, len, 0, true, true)) return "Could not read the audio";
    std::vector<float> m ((size_t) len, 0.f);
    for (int c = 0; c < chans; ++c)
    {
        const float* p = buf.getReadPointer (c);
        for (int i = 0; i < len; ++i) m[(size_t) i] += p[i] / (float) chans;
    }
    // cut the silent end (saves CPU), keep at least 10 ms
    float peak = 0.f; for (float x : m) peak = std::max (peak, std::abs (x));
    if (peak < 1.0e-6f) return "The IR is silent";
    int last = len - 1;
    while (last > (int) (reader->sampleRate * 0.01) && std::abs (m[(size_t) last]) < peak * 3.0e-5f) --last;
    m.resize ((size_t) last + 1);

    if (keepCopy && name.isNotEmpty())                               // into the library, for presets that use it
    {
        const auto f = irLibraryFile (name);
        if (f.getParentDirectory().createDirectory().wasOk()) f.replaceWithData (wavBytes.getData(), wavBytes.getSize());
    }
    const double ms = 1000.0 * (double) m.size() / reader->sampleRate;
    juce::String meta;
    meta << "Your IR  ·  " << juce::String (reader->sampleRate / 1000.0, reader->sampleRate == std::floor (reader->sampleRate / 1000.0) * 1000.0 ? 0 : 1)
         << " kHz  ·  " << juce::String ((int) std::lround (ms)) << " ms" << (chans > 1 ? "  ·  stereo as mono" : "");
    {
        const juce::ScopedLock sl (irLock);
        auto& u = user[slot];
        u.name = name.isNotEmpty() ? name.substring (0, 60) : juce::String ("My IR");
        u.meta = meta;
        u.data = std::move (m);
        u.rate = reader->sampleRate;
        u.atSr.clear(); u.atSrRate = 0;
        ++u.gen;
    }
    updateCab (true);
    return {};
}

void CerberusProcessor::clearUserIR (int slot)
{
    if (slot < 0 || slot > 1) return;
    {
        const juce::ScopedLock sl (irLock);
        auto& u = user[slot];
        if (u.data.empty()) return;
        const int g = u.gen + 1; u = UserIR {}; u.gen = g;
    }
    updateCab (true);
}

juce::var CerberusProcessor::userIRInfo (int slot) const
{
    const juce::ScopedLock sl (irLock);
    const auto& u = user[juce::jlimit (0, 1, slot)];
    if (u.data.empty()) return {};
    auto* o = new juce::DynamicObject();
    o->setProperty ("n", u.name); o->setProperty ("m", u.meta);
    return juce::var (o);
}

void CerberusProcessor::setParamFromUi (const juce::String& id, float value, bool wrapGesture)
{
    if (auto* p = apvts.getParameter (id))
    {
        const float norm = p->convertTo0to1 (value);
        if (std::abs (p->getValue() - norm) < 1.0e-7f) return;
        if (wrapGesture) p->beginChangeGesture();
        p->setValueNotifyingHost (norm);
        if (wrapGesture) p->endChangeGesture();
    }
}

// ------------------------------------------------------------------------- saved state
void CerberusProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement root ("CERBERUS");
    root.setAttribute ("version", CERBERUS_VERSION_STRING);
    if (auto x = apvts.copyState().createXml()) root.addChildElement (x.release());
    {
        const juce::ScopedLock sl (irLock);
        for (int s = 0; s < 2; ++s)
        {
            const auto& u = user[s];
            if (u.data.empty()) continue;
            auto* e = root.createNewChildElement ("UserIR");
            e->setAttribute ("slot", s); e->setAttribute ("name", u.name); e->setAttribute ("meta", u.meta);
            e->setAttribute ("rate", u.rate);
            e->setAttribute ("data", juce::MemoryBlock (u.data.data(), u.data.size() * sizeof (float)).toBase64Encoding());
        }
    }
    root.createNewChildElement ("UI")->setAttribute ("json", getUiState());
    copyXmlToBinary (root, dest);
}

void CerberusProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName ("CERBERUS")) return;
    if (auto* st = xml->getChildByName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*st));
    {
        const juce::ScopedLock sl (irLock);
        for (auto& u : user) { const int g = u.gen + 1; u = UserIR {}; u.gen = g; }
        for (auto* e : xml->getChildWithTagNameIterator ("UserIR"))
        {
            const int s = e->getIntAttribute ("slot", -1);
            if (s < 0 || s > 1) continue;
            juce::MemoryBlock mb;
            if (! mb.fromBase64Encoding (e->getStringAttribute ("data")) || mb.getSize() < sizeof (float)) continue;
            auto& u = user[s];
            u.data.assign ((const float*) mb.getData(), (const float*) mb.getData() + mb.getSize() / sizeof (float));
            u.rate = e->getDoubleAttribute ("rate", 48000.0);
            u.name = e->getStringAttribute ("name"); u.meta = e->getStringAttribute ("meta");
            ++u.gen;
        }
    }
    if (auto* ui = xml->getChildByName ("UI")) setUiState (ui->getStringAttribute ("json"));
    ++stateGen;
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr && juce::MessageManager::getInstance()->isThisTheMessageThread())
        updateCab (true);
    else
    {
        const juce::ScopedLock sl (irLock);
        builtKey = {};                                            // the timer rebuilds it
    }
}

juce::AudioProcessorEditor* CerberusProcessor::createEditor()
{
   #if CERBERUS_NO_EDITOR
    return nullptr;
   #else
    return new CerberusEditor (*this);
   #endif
}
bool CerberusProcessor::hasEditor() const
{
   #if CERBERUS_NO_EDITOR
    return false;
   #else
    return true;
   #endif
}
} // namespace cerb

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new cerb::CerberusProcessor(); }
