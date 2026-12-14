#pragma once
/*  Obsidian Synth · the synth engine: a pool of voices, one per note.

    Each voice:  oscillators A and B (wavetables, 1-7 unison copies spread across the stereo field, SUPER = 7 saws), SUB,
    NOISE  ->  DRIVE (2x oversampled)  ->  FILTER (Ladder 24/12, Lowpass, Bandpass, Highpass, Notch, Vowel)  ->  AMP
    envelope  ->  CHARACTER (8-bit, VHS)  ->  LFO volume / pan  ->  out.  The sound follows the browser preview
    (ui/src/synth.js); what is better here:
      - polyphony: every note has its own envelopes, filter and LFO (POLY, up to 16 notes), or one voice (MONO, LEGATO)
        with a note stack (let go of a key and it returns to the one still held), glide, the sustain pedal
      - no allocations, locks or system calls on the audio thread: the voices are made once, up front
      - every knob moves smoothly while notes play (levels, pitch, shape, detune, filter, LFO, envelopes); only switches
        that change what a voice is made of (a waveform, a unison count, the filter type...) re-make the playing voices,
        crossfaded over 20 ms so nothing clicks
      - a stolen voice fades out in 5 ms; a retriggered note starts from where its envelope is (no clicks)
      - band-limited wavetables with up to 1024 harmonics (mip-mapped and blended), shape morphing, a ZDF filter that
        stays stable under fast sweeps, a drive with real 2x oversampling, guards against NaN / runaway states       */
#include "Prims.h"
#include "Wavetables.h"
#include "../Params.h"
#include <array>

namespace obs
{
class Engine
{
public:
    static constexpr int MAX_POLY = 16, POOL = 48, MAX_OSC = 15, SUB = 32;

    void prepare (double sampleRate);
    void reset() noexcept;                            // silence now (all voices gone, states cleared)
    void setBpm (double b) noexcept { bpm = b; }

    // ---------------------------------------------------------------- events (the processor calls them between renders)
    void noteOn (int note, float vel, const Snapshot& S) noexcept;
    void noteOff (int note, const Snapshot& S) noexcept;
    void sustainPedal (bool down, const Snapshot& S) noexcept;
    void allNotesOff (const Snapshot& S) noexcept;    // release everything (CC 123, a mode change)
    void allSoundOff() noexcept;                      // fade everything out in 5 ms (CC 120)
    /** the wheels: pitch wheel -1..1 (times the PITCH BEND range), mod wheel 0..1 (5.5 Hz vibrato up to 60 cents); the
        on-screen KEYS' bend (semitones) and mod add to them */
    void setPitchWheel (float v) noexcept { wheelBend = v; }
    void setModWheel (float v) noexcept { wheelMod = v; }
    void setUiWheels (float bendSemis, float mod) noexcept { uiBend = bendSemis; uiMod = mod; }

    /** after the parameters changed (once per block, before rendering) */
    void paramsChanged (const Snapshot& now, const Snapshot& before) noexcept;
    /** renders n samples (any n) of every voice, after the synth's output level, ADDED to L / R */
    void render (const Snapshot& S, float* L, float* R, int n) noexcept;

    // ---------------------------------------------------------------- for the display / tests
    int activeVoices() const noexcept;
    int lastNote() const noexcept { return lastNoteOn; }
    bool anyGate() const noexcept;                    // a key (or the pedal) holds a note
    int voicesStolen() const noexcept { return stolen; }

private:
    struct Osc
    {
        uint8_t src = 0, idx = 0, cnt = 1, wave = 0;  // src: 0 A, 1 B, 2 SUB; wave: table (SUPER reads the saw)
        bool super = false, odd = false;
        double ph = 0, ratio = 1;
        float gl = 0, gr = 0;                         // gain x pan at the end of the last sub-block (ramps from there)
        int shp0 = 0, shp1 = 0; float shFrac = 0;     // SHAPE: the two nearest tables and the blend
    };
    enum Stage : uint8_t { ATTACK, DECAY, RELEASE, DONE };
    struct Voice
    {
        bool used = false, keyDown = false, sustained = false, killing = false, fading = false;
        int note = 60; float vel = .8f; uint64_t age = 0;
        // structure (fixed while the voice lives; a change re-makes it)
        int nOsc = 0; Osc osc[MAX_OSC];
        bool noise = false, fOn = true; int ft = 0, nf = 0, ch = 0;
        bool lfoOn = false; int lfoShape = 0, lfoTarget = 0;
        // pitch (semitones, glides)
        double pitch = 60, pitchT = 60, glideCoef = 1;
        // amp envelope
        Stage stage = DONE; double amp = 0, peak = .9, attStep = 0, killStep = 0, kill = 1, fade = 1, fadeStep = 0;
        // filter envelope: a level 0..1 through the shape's points (the cutoff is base * 2^(amount * 6 * level))
        double fLevel = 0; int fPt = 0, fN = 0; double fT = 0, fFrom = 0; float fPts[8][2] {}; bool fRel = false; double fEnvAmt = 0;
        double cutSm = 1000, resK[3] {}, driveSm = 1, keyMul = 1;
        Svf2 flt[3]; float vowelG[3] { 1, 1, 1 }; Halfband2x2 os;
        Svf::Coefs coef[3]; double cFor = -1, cK = -1;            // the filter's coefficients, made again only when the cutoff moves
        double hzFor = -1e9, hzNow = 0; float tuneFor = 0;
        bool fresh = true; double lvLast = 0, amtLast = 0, hzLast = 0, oddLast = 1, gLast[3] {}, gNow[3] {};   // the last block's end (each block ramps from it)                            // the pitch in Hz / sr, made again only when it moves
        Svf2 vhs; double charPh = 0, charRate = 0, charCents = 0;
        double lfoPh = 0, rndA = 0, rndT = 0; int rndLeft = 0; double lfoFade = 1, lfoFadeStep = 0;
        double noiseL = 0; Rng rng;
    };

    void startVoice (Voice& v, int note, float vel, const Snapshot& S) noexcept;
    void configure (Voice& v, const Snapshot& S) noexcept;          // the structure from the settings
    void trigger (Voice& v, float vel, const Snapshot& S, bool retrigAmp) noexcept;
    void release (Voice& v, const Snapshot& S) noexcept;
    void kill (Voice& v, double sec) noexcept;
    Voice* freeVoice() noexcept;
    void stealDownTo (int limit) noexcept;
    void renderVoice (Voice& v, const Snapshot& S, const float* centsG, float* L, float* R, int n) noexcept;
    void remakeVoices (const Snapshot& S) noexcept;                 // the structure changed: crossfade every voice to a new one
    double tuneHz (double semis, const Snapshot& S) const noexcept { return 440.0 * std::exp2 ((semis - 69.0) / 12.0) * (S[P_tune] / 440.0); }
    double lfoHz (const Snapshot& S) const noexcept;
    static double lfoValue (const Voice& v, double phase) noexcept;
    Voice* monoVoice() noexcept;

    double sr = 48000, bpm = 120;
    std::array<Voice, POOL> voices {};
    uint64_t ageCounter = 0;
    int lastNoteOn = -1, stolen = 0;
    bool pedal = false;
    int stack[128] {}; int stackN = 0;                               // MONO / LEGATO: the keys held, oldest first
    int remakeIn = -1;                                               // samples until the voices are re-made (-1: no)
    double outGain = .5;
    float wheelBend = 0, wheelMod = 0, uiBend = 0, uiMod = 0;
    double bendSm = 0, vibSm = 0, vibPh = 0;
    float centsBuf[SUB] {};
    float bufL[SUB] {}, bufR[SUB] {};
    Svf::Coefs vhsC;
    Rng rng;
};
} // namespace obs
