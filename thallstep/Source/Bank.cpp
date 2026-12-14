#include "Bank.h"

namespace thall
{
std::unique_ptr<Bank> makeBank (const BankKey& k)
{
    auto b = std::make_unique<Bank>();
    b->key = k;
    if (k.kit)
    {
        const double r = mtof (kitRootMidi (k.key));
        for (int s = 0; s < numSounds; ++s)
            b->slot[(size_t) s] = render (s, r, k.bpm, k.sr, 1000u + (uint32_t) s);
    }
    else if (sound (k.sound).pitched)
    {
        for (int n = lowNote; n <= highNote; ++n)
            b->slot[(size_t) n] = render (k.sound, playRoot (n), k.bpm, k.sr, 7000u + (uint32_t) (k.sound * 131 + n));
    }
    else
        b->slot[60] = render (k.sound, playRoot (60), k.bpm, k.sr, 7000u + (uint32_t) k.sound);
    return b;
}

BankMaker::BankMaker() : juce::Thread ("Thallstep sounds")
{
    startThread (juce::Thread::Priority::low);
}

BankMaker::~BankMaker()
{
    signalThreadShouldExit();
    notify();
    stopThread (10000);
    cur = nullptr;
}

void BankMaker::request (const BankKey& k)
{
    {
        const juce::SpinLock::ScopedLockType sl (wantLock);
        wanted = k;
    }
    pending = true;
    notify();
}

void BankMaker::publish (std::unique_ptr<Bank> b)
{
    const juce::ScopedLock sl (lock);
    auto* old = cur.load();
    if (old != nullptr)
        old->retiredAt = juce::Time::getMillisecondCounter();
    cur.store (b.get(), std::memory_order_release);
    live.push_back (std::move (b));
}

void BankMaker::makeNow (const BankKey& k)
{
    if (auto* c = current(); c != nullptr && c->key == k)
        return;
    publish (makeBank (k));
}

void BankMaker::collect()
{
    const juce::ScopedLock sl (lock);
    const auto now = juce::Time::getMillisecondCounter();
    for (auto it = live.begin(); it != live.end();)
    {
        auto* b = it->get();
        if (b != cur.load() && b->retiredAt != 0 && b->users.load() == 0 && now - b->retiredAt > 3000)
            it = live.erase (it);
        else
            ++it;
    }
}

void BankMaker::run()
{
    while (! threadShouldExit())
    {
        wait (500);
        collect();
        if (! pending.exchange (false))
            continue;
        BankKey k;
        {
            const juce::SpinLock::ScopedLockType sl (wantLock);
            k = wanted;
        }
        if (auto* c = current(); c != nullptr && c->key == k)
            continue;
        auto b = makeBank (k);
        if (threadShouldExit())
            return;
        // a newer request came in while making this one: still publish (closer than before)
        publish (std::move (b));
    }
}
}
