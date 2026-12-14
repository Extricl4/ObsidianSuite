#pragma once
#include "Sounds.h"
#include <juce_core/juce_core.h>
#include <atomic>
#include <array>
#include <list>
#include <memory>

namespace thall
{
// What a bank holds: the sound(s) rendered for one setting.
struct BankKey
{
    bool kit = false;
    int sound = 0;       // PLAY mode
    int key = 0;         // KIT mode root (C..B)
    double bpm = 140.0;  // only matters for tempo sounds
    double sr = 48000.0;
    bool operator== (const BankKey& o) const
    {
        return kit == o.kit && sr == o.sr && (kit ? key == o.key : sound == o.sound)
            && std::abs (bpm - o.bpm) < 0.05;
    }
    bool operator!= (const BankKey& o) const { return ! (*this == o); }
};

// PLAY: slot = MIDI note (pitched sounds are made for every note from A0 to C8),
//       unpitched sounds live in slot 60 and are sped up / slowed down.
// KIT:  slot = sound index, all made in the chosen key.
struct Bank
{
    BankKey key;
    std::array<Buffer, 128> slot;
    std::atomic<int> users { 0 };
    juce::uint32 retiredAt = 0;
};

constexpr int lowNote = 21, highNote = 108;
constexpr int kitBase = 36;   // KIT mode: C1 = the first sound, then one key per sound

inline int kitRootMidi (int key) { return key < 4 ? 36 + key : 24 + key; } // the page's root for each key
inline double playRoot (int note) { return mtof (note - 24); }             // C3 (MIDI 60) = the page's C

std::unique_ptr<Bank> makeBank (const BankKey&);

// Makes banks on a background thread and hands them to the audio thread.
class BankMaker : private juce::Thread
{
public:
    BankMaker();
    ~BankMaker() override;

    void request (const BankKey&);     // audio thread: cheap, lock-free
    Bank* current() const { return cur.load (std::memory_order_acquire); }
    void makeNow (const BankKey&);     // message thread / offline: blocks until ready
    void collect();                    // frees retired banks nobody plays any more

private:
    void run() override;
    void publish (std::unique_ptr<Bank>);

    std::atomic<Bank*> cur { nullptr };
    juce::CriticalSection lock;          // guards the lists (never taken on the audio thread)
    std::list<std::unique_ptr<Bank>> live;
    std::atomic<bool> pending { false };
    BankKey wanted;
    juce::SpinLock wantLock;
};
}
