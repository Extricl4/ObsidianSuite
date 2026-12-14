#include "HubProcessor.h"
#if ! OBS_HUB_TEST
 #include "HubEditor.h"
#endif

namespace hub
{
HubProcessor::HubProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    formats.addFormat (new juce::VST3PluginFormat());
}

HubProcessor::~HubProcessor()
{
    cancelPendingUpdate();
    unloadInstrument();
}

Instrument HubProcessor::currentInfo() const
{
    auto cat = updates->catalog();
    if (auto* i = findInstrument (cat, current.id))
        return *i;
    return {};
}

bool HubProcessor::loadMissing (juce::String& error)
{
    if (missingId.isEmpty())
        return false;
    auto st = missingState;
    return loadInstrument (missingId, error, &st);
}

bool HubProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    auto out = l.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void HubProcessor::prepareInner (juce::AudioPluginInstance& p)
{
    // instruments: no audio input, stereo output if they allow it
    auto layout = p.getBusesLayout();
    for (auto& in : layout.inputBuses)  in = juce::AudioChannelSet::disabled();
    if (! layout.outputBuses.isEmpty()) layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    if (! p.setBusesLayout (layout))
        p.enableAllBuses();
    p.setRateAndBufferSizeDetails (rate, block);
    p.setNonRealtime (isNonRealtime());
    p.prepareToPlay (rate, block);
}

void HubProcessor::prepareToPlay (double sr, int bs)
{
    rate = sr;
    block = juce::jmax (1, bs);
    prepared = true;
    scratch.setSize (8, block * 2, false, true, false);
    if (inner != nullptr)
    {
        inner->releaseResources();
        prepareInner (*inner);
        setLatencySamples (inner->getLatencySamples());
    }
}

void HubProcessor::releaseResources()
{
    if (inner != nullptr)
        inner->releaseResources();
}

double HubProcessor::getTailLengthSeconds() const
{
    return inner != nullptr ? inner->getTailLengthSeconds() : 0.0;
}

void HubProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals nd;
    const juce::ScopedTryLock sl (audioLock);
    const int n = buffer.getNumSamples();
    auto* p = sl.isLocked() ? inner.get() : nullptr;
    if (p == nullptr || p->isSuspended())
    {
        buffer.clear();
        return;
    }

    const int ch = juce::jmax (1, p->getTotalNumInputChannels(), p->getTotalNumOutputChannels());
    if (ch > scratch.getNumChannels() || n > scratch.getNumSamples())
        scratch.setSize (juce::jmax (ch, scratch.getNumChannels()), juce::jmax (n, scratch.getNumSamples()), false, true, true);

    juce::AudioBuffer<float> view (scratch.getArrayOfWritePointers(), ch, n);
    view.clear();
    p->setPlayHead (getPlayHead());
    p->processBlock (view, midi);

    const int outs = p->getTotalNumOutputChannels();
    for (int c = 0; c < buffer.getNumChannels(); ++c)
    {
        if (outs <= 0) { buffer.clear (c, 0, n); continue; }
        buffer.copyFrom (c, 0, view, juce::jmin (c, outs - 1), 0, n);
    }
}

bool HubProcessor::loadInstrument (const juce::String& id, juce::String& error, const juce::MemoryBlock* state)
{
    auto cat = updates->catalog();
    auto* ins = findInstrument (cat, id);
    if (ins == nullptr)
    {
        error = "Unknown instrument '" + id + "'";
        return false;
    }
    auto inst = library->best (*ins);
    if (! inst.valid())
    {
        error = ins->name + " isn't installed";
        return false;
    }
    return loadFile (*ins, inst, error, state);
}

bool HubProcessor::loadFile (const Instrument& ins, const Installed& inst, juce::String& error, const juce::MemoryBlock* state)
{
    JUCE_ASSERT_MESSAGE_THREAD

    juce::OwnedArray<juce::PluginDescription> types;
    juce::VST3PluginFormat vst3;
    vst3.findAllTypesForFile (types, inst.vst3.getFullPathName());
    juce::PluginDescription* desc = nullptr;
    for (auto* d : types)
        if (d->isInstrument || desc == nullptr)
            desc = d;
    if (desc == nullptr)
    {
        error = "Couldn't open " + inst.vst3.getFullPathName();
        loadError = error;
        return false;
    }

    juce::String err;
    auto fresh = formats.createPluginInstance (*desc, rate, block, err);
    if (fresh == nullptr)
    {
        error = "Couldn't start " + ins.name + (err.isNotEmpty() ? ": " + err : juce::String());
        loadError = error;
        return false;
    }

    if (state != nullptr && state->getSize() > 0)
        fresh->setStateInformation (state->getData(), (int) state->getSize());
    prepareInner (*fresh);

    swapping = true;
    sendSynchronousChangeMessage();   // let the window drop the old instrument's editor first
    swapping = false;
    std::unique_ptr<juce::AudioPluginInstance> old;
    {
        const juce::ScopedLock sl (audioLock);
        old = std::move (inner);
        inner = std::move (fresh);
        current = inst;
    }
    if (old != nullptr)
    {
        if (auto* ed = old->getActiveEditor())
            delete ed;
        old->releaseResources();
        old.reset();
    }
    setLatencySamples (inner->getLatencySamples());
    missingId = {};
    missingState.reset();
    loadError = {};
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    sendChangeMessage();
    return true;
}

bool HubProcessor::reloadNewest (juce::String& error)
{
    if (inner == nullptr)
        return false;
    juce::MemoryBlock st;
    inner->getStateInformation (st);
    return loadInstrument (current.id, error, &st);
}

void HubProcessor::unloadInstrument()
{
    swapping = true;
    sendSynchronousChangeMessage();
    swapping = false;
    std::unique_ptr<juce::AudioPluginInstance> old;
    {
        const juce::ScopedLock sl (audioLock);
        old = std::move (inner);
        current = {};
    }
    if (old != nullptr)
    {
        if (auto* ed = old->getActiveEditor())
            delete ed;
        old->releaseResources();
    }
    setLatencySamples (0);
    sendChangeMessage();
}

void HubProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement x ("OBSIDIAN_HUB");
    x.setAttribute ("version", OBS_HUB_VERSION);
    x.setAttribute ("library", showLibrary);
    if (inner != nullptr)
    {
        x.setAttribute ("instrument", current.id);
        x.setAttribute ("tag", current.tag);
        juce::MemoryBlock st;
        inner->getStateInformation (st);
        x.setAttribute ("state", st.toBase64Encoding());
    }
    else if (missingId.isNotEmpty())
    {
        x.setAttribute ("instrument", missingId);
        x.setAttribute ("state", missingState.toBase64Encoding());
    }
    copyXmlToBinary (x, dest);
}

void HubProcessor::setStateInformation (const void* data, int size)
{
    auto x = getXmlFromBinary (data, size);
    if (x == nullptr || ! x->hasTagName ("OBSIDIAN_HUB"))
        return;
    {
        const juce::ScopedLock sl (pendingLock);
        pendingId = x->getStringAttribute ("instrument");
        pendingState.reset();
        pendingState.fromBase64Encoding (x->getStringAttribute ("state"));
        hasPending = true;
        showLibrary = x->getBoolAttribute ("library", pendingId.isEmpty());
    }
    if (juce::MessageManager::existsAndIsCurrentThread())
        handleAsyncUpdate();
    else
        triggerAsyncUpdate();
}

void HubProcessor::handleAsyncUpdate()
{
    juce::String id;
    juce::MemoryBlock st;
    {
        const juce::ScopedLock sl (pendingLock);
        if (! hasPending) return;
        id = pendingId;
        st = pendingState;
        hasPending = false;
    }
    if (id.isEmpty())
    {
        unloadInstrument();
        return;
    }
    juce::String err;
    if (! loadInstrument (id, err, &st))
    {
        unloadInstrument();
        missingId = id;          // keep the project's sound for when it's installed
        missingState = st;
        loadError = err;
        showLibrary = true;
        sendChangeMessage();
    }
}

juce::AudioProcessorEditor* HubProcessor::createEditor()
{
   #if OBS_HUB_TEST
    return nullptr;
   #else
    return new HubEditor (*this);
   #endif
}
}

#if ! OBS_HUB_TEST
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new hub::HubProcessor(); }
#endif
