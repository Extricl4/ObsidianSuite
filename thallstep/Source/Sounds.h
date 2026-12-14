#pragma once
#include <vector>
#include <cstdint>
#include <string>
#include <cmath>

// Thallstep's sounds: a straight port of the "Hardtekk and Dubstep Beat Maker" page
// (every sound is made sample by sample, nothing is sampled). Each render gives a mono one-shot.
namespace thall
{
using Buffer = std::vector<float>;

enum Category { kick, clap, hat, bass, lead, fx, numCategories };

struct SoundInfo
{
    const char* name;
    Category cat;
    bool pitched;    // follows the key / the note played
    bool tempo;      // its length follows the DAW's tempo
};

constexpr int numSounds = 26;
const SoundInfo& sound (int index);
const char* categoryName (Category);
int firstSoundOf (Category);
int countOf (Category);

// root = the sound's root frequency (the page's "key"), bpm = tempo, sr = sample rate.
Buffer render (int index, double root, double bpm, double sr, uint32_t seed);

inline double mtof (double m) { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); }
}
