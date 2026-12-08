#pragma once
// =============================================================================
//  CERBERUS · the cab: the impulse response the convolution plays.
//
//  Slot A and slot B each hold either a built-in cab or the user's own WAV.
//   - Built-in cabs are drawn, not recorded: each one is a tone curve (low
//     roll-off, cone resonance, mid notch, presence peak, top roll-off) shaped
//     further by the chosen mic, where the mic sits on the speaker and its
//     distance. On top come the details of a real box: the port (or sealed
//     low end), the box's standing waves, the cone breaking up into narrow
//     peaks and dips (seeded per cab, moving with the mic), the neighbouring
//     speakers and a floor/baffle reflection that grows with distance. The
//     curve is turned into a minimum-phase impulse response.
//   - A user IR plays as it is; mic, position and distance then add a gentle
//     correction curve (relative to the default mic setting), so those controls
//     still do something sensible.
//  The two slots are mixed by BLEND, then the result is level-matched over the
//  bass range (60 Hz .. 1 kHz), so changing cabs doesn't jump in loudness.
//  The page draws the smooth tone curve (toneDb; ui/Main.dc.html: cabDb).
// =============================================================================
#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

namespace cerb::cab
{
struct Spec
{
    int irA = 0, irB = 2;
    float blend = 0.f;               // 0 = A only .. 1 = B only
    int mic = 0;
    float posX = 0.34f, posY = -0.2f; // mic position on the cone, -1..1
    float dist = 0.2f;               // 0 = against the grille .. 1 = far
    const std::vector<float>* userA = nullptr;   // the user's IR (mono, at the engine's rate), or null
    const std::vector<float>* userB = nullptr;
};

constexpr int kNumCabs = 6, kNumMics = 6;

/** The tone curve (dB) of built-in cab `cab` heard through the mic described by spec, at frequency f. */
float builtinDb (int cab, const Spec& s, float f);
/** The smooth tone curve alone (what the page draws), without the box's fine detail. */
float toneDb (int cab, const Spec& s, float f);
/** The correction a user IR gets from the mic settings (0 dB at the default mic setting). */
float userCorrectionDb (const Spec& s, float f);

/** The final mono impulse response for the convolution, at sample rate sr. */
juce::AudioBuffer<float> build (const Spec& s, double sr);

/** Band-limited resampling of an IR (windowed sinc, Kaiser, cut-off below both Nyquists): a 96 kHz IR
    played at 48 kHz doesn't fold its top octave back down as hiss. */
std::vector<float> resample (const std::vector<float>& x, double fromRate, double toRate);

/** Minimum-phase impulse response (length len) with the magnitude given by magDb(f). */
std::vector<float> minimumPhase (float (*magDb) (const void* ctx, float f), const void* ctx, double sr, int len);
} // namespace cerb::cab
