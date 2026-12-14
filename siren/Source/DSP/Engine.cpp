#include "Engine.h"

namespace obs
{
static const double kDivBeats[] = { 4, 2, 1, .5, 1.0 / 3, .25, 1.0 / 6, .125 };
static const double kBends[] = { 2, 7, 12, 24 };
static const float kVowels[5][3] = { { 800, 1150, 2900 }, { 400, 1600, 2700 }, { 350, 2300, 3000 }, { 450, 800, 2830 }, { 325, 700, 2530 } };
static double vowelF (double cut, int k) noexcept
{
    const double x = clampd (std::log (std::max (1.0, cut) / 80.0) / std::log (8000.0 / 80.0), 0, 1) * 4.0;
    const int i = std::min (3, (int) std::floor (x)); const double t = x - i;
    return kVowels[i][k] + (kVowels[i + 1][k] - kVowels[i][k]) * t;
}
enum { MODE_POLY = 0, MODE_MONO = 1, MODE_LEGATO = 2 };

/* ================================================================== setup */
void Engine::prepare (double sampleRate)
{
    sr = sampleRate > 1000 ? sampleRate : 48000;
    Wavetables::build();
    rng.seed (0x51A7u);
    vhsC = Svf::make (5200, kFromDbQ (1.0), sr);                 // VHS: a lowpass at 5.2 kHz
    reset();
}

void Engine::reset() noexcept
{
    for (auto& v : voices) { v.used = false; v.stage = DONE; }
    stackN = 0; pedal = false; remakeIn = -1;
    bendSm = vibSm = vibPh = 0; wheelBend = wheelMod = 0;           // (the wheels back to the middle / off too)
}

double Engine::lfoHz (const Snapshot& S) const noexcept
{
    return S.on (P_lfo_sync) ? bpm / 60.0 / kDivBeats[std::max (0, std::min (7, S.ch (P_lfo_div)))] : (double) S[P_lfo_rate];
}

/* what a voice is made of: which oscillators, which filter, which LFO (synth.js makeVoice) */
void Engine::configure (Voice& v, const Snapshot& S) noexcept
{
    v.nOsc = 0;
    auto add = [&] (int src)
    {
        const int on = src ? P_b_on : P_a_on, wv = src ? P_b_wave : P_a_wave, vo = src ? P_b_voices : P_a_voices;
        if (! S.on (on)) return;
        const int w = std::max (0, std::min (4, S.ch (wv)));
        const bool super = w == 4;
        const int cnt = super ? 7 : std::max (1, std::min (7, S.ch (vo)));
        for (int i = 0; i < cnt && v.nOsc < MAX_OSC; ++i)
        {
            Osc& o = v.osc[v.nOsc++];
            o = Osc {}; o.src = (uint8_t) src; o.idx = (uint8_t) i; o.cnt = (uint8_t) cnt; o.wave = (uint8_t) (super ? 0 : w); o.super = super;
            o.ph = cnt > 1 ? v.rng.uni() : 0.0;          // unison copies start at random phases (no flam at the attack)
        }
    };
    add (0); add (1);
    if (S.on (P_sn_on) && v.nOsc < MAX_OSC)
    {
        Osc& o = v.osc[v.nOsc++];
        o = Osc {}; o.src = 2; o.wave = (uint8_t) (S.ch (P_sub_wave) == 1 ? 1 : 3);
    }
    for (int i = 0; i < v.nOsc; ++i) v.osc[i].odd = (i % 2) == 1;
    v.noise = S.on (P_sn_on);
    v.fOn = S.on (P_flt_on); v.ft = std::max (0, std::min (6, S.ch (P_flt_type)));
    v.nf = ! v.fOn ? 0 : v.ft == 6 ? 3 : (v.ft == 0 ? 2 : 1);
    if (v.ft == 6) { v.vowelG[0] = 2.2f; v.vowelG[1] = .7f * 2.2f; v.vowelG[2] = .35f * 2.2f; }
    else { v.vowelG[0] = v.vowelG[1] = v.vowelG[2] = 1.f; }
    v.ch = std::max (0, std::min (3, S.ch (P_char)));
    v.charRate = v.ch == 3 ? .55 : v.ch == 1 ? .23 : 0; v.charCents = v.ch == 3 ? 14 : v.ch == 1 ? 3 : 0;
    v.lfoOn = S.on (P_lfo_on); v.lfoShape = std::max (0, std::min (5, S.ch (P_lfo_shape))); v.lfoTarget = std::max (0, std::min (4, S.ch (P_lfo_target)));
}

void Engine::startVoice (Voice& v, int note, float vel, const Snapshot& S) noexcept
{
    v.used = true; v.keyDown = true; v.sustained = v.killing = v.fading = false;
    v.note = note; v.vel = vel; v.age = ++ageCounter;
    v.rng.seed ((uint32_t) (0x9E3779B9u * (uint32_t) v.age + (uint32_t) note * 2654435761u));
    configure (v, S);
    for (auto& f : v.flt) { f[0].reset(); f[1].reset(); }
    v.os[0].reset(); v.os[1].reset(); v.vhs[0].reset(); v.vhs[1].reset();
    v.lfoPh = 0; v.rndA = v.rndT = 0; v.rndLeft = 0;
    v.charPh = v.rng.uni();                                       // the wobbles drift apart from note to note
    v.noiseL = 0;
    v.pitch = v.pitchT = note; v.glideCoef = 1; v.hzFor = -1e9; v.cFor = -1;
    v.amp = 0; v.kill = 1; v.fade = 1; v.fadeStep = 0;
    v.fLevel = 0;
    // the filter starts where it will be (no swoop from somewhere else)
    v.cutSm = std::log2 (std::max (20.0f, S[P_flt_cutoff]));
    const double r = S[P_flt_res] / 100.0;
    v.resK[0] = v.ft == 6 ? kFromQ (5 + r * 14) : v.ft == 0 ? kFromDbQ (.7 + r * 12) : v.ft == 1 ? kFromDbQ (.7 + r * 16) : (v.ft == 3 || v.ft == 5) ? kFromQ (.7 + r * 14) : kFromDbQ (.7 + r * 14);
    v.resK[1] = v.ft == 6 ? v.resK[0] : kFromDbQ (.7); v.resK[2] = v.resK[0];
    v.driveSm = 1 + S[P_flt_drive] / 100.0 * 5 + (v.ch == 1 ? .6 : 0);
    trigger (v, vel, S, true);
}

/* a key: the amp envelope (attack from where it is now), the filter envelope from the start, the LFO fading in */
void Engine::trigger (Voice& v, float vel, const Snapshot& S, bool retrigAmp) noexcept
{
    v.vel = vel;
    const double dyn = S[P_dyn] / 100.0;
    v.peak = .9 * (1 - dyn + dyn * vel);
    if (! retrigAmp) return;
    v.stage = ATTACK;
    v.attStep = (v.peak - v.amp) / std::max (1.0, S[P_env_a_att] / 1000.0 * sr);
    // filter envelope: up to 8 points, their times stretched by SPEED; each point at least 1 ms after the one before
    const int n = std::max (1, std::min (8, S.ch (P_fenv_n)));
    const double sp = 100.0 / std::max (25.0f, S[P_fenv_speed]);
    double tt = 0;
    for (int i = 0; i < n; ++i)
    {
        const double at = std::max (std::max (.003, S[P_fenv_t1 + 2 * i] / 1000.0 * sp), tt + .001);
        v.fPts[i][0] = (float) at; v.fPts[i][1] = clampf (S[P_fenv_l1 + 2 * i] / 100.f, 0.f, 1.f); tt = at;
    }
    v.fN = n; v.fPt = 0; v.fT = 0; v.fFrom = v.fLevel; v.fRel = false;
    v.fEnvAmt = S.on (P_env_f_on) ? S[P_flt_env] / 100.0 * (.6 + .4 * vel) : 0.0;
    const double fade = S[P_lfo_fade] / 1000.0;
    if (fade > 0) { v.lfoFade = 0; v.lfoFadeStep = 1.0 / (fade * sr); } else { v.lfoFade = 1; v.lfoFadeStep = 0; }
}

void Engine::release (Voice& v, const Snapshot&) noexcept
{
    v.keyDown = false; v.sustained = false;
    if (v.stage != DONE) v.stage = RELEASE;
    v.fRel = true;
}

void Engine::kill (Voice& v, double sec) noexcept
{
    if (v.killing) return;
    v.killing = true; v.keyDown = false; v.sustained = false;
    v.killStep = 1.0 / std::max (1.0, sec * sr);
}

Engine::Voice* Engine::freeVoice() noexcept
{
    for (auto& v : voices) if (! v.used) return &v;
    // every slot busy (fading voices): take the quietest of those being killed, else the oldest
    Voice* best = nullptr;
    for (auto& v : voices) if (v.killing && (best == nullptr || v.kill * v.amp < best->kill * best->amp)) best = &v;
    if (best == nullptr) for (auto& v : voices) if (best == nullptr || v.age < best->age) best = &v;
    best->used = false;
    return best;
}

/* the voice to give up when there are too many: one already let go (the quietest), then one held by the pedal (the oldest),
   then the oldest held */
void Engine::stealDownTo (int limit) noexcept
{
    for (;;)
    {
        int count = 0;
        for (auto& v : voices) if (v.used && ! v.killing) ++count;
        if (count <= limit) return;
        Voice* victim = nullptr; int rank = 99;
        for (auto& v : voices)
        {
            if (! v.used || v.killing) continue;
            const int r = (v.stage == RELEASE || v.stage == DONE) ? 0 : v.sustained ? 1 : 2;
            if (victim == nullptr || r < rank || (r == rank && (r == 0 ? v.amp < victim->amp : v.age < victim->age))) { victim = &v; rank = r; }
        }
        if (victim == nullptr) return;
        kill (*victim, .005); ++stolen;
    }
}

Engine::Voice* Engine::monoVoice() noexcept
{
    Voice* best = nullptr;
    for (auto& v : voices) if (v.used && ! v.killing && (best == nullptr || v.age > best->age)) best = &v;
    return best;
}

/* ================================================================== events */
void Engine::noteOn (int note, float vel, const Snapshot& S) noexcept
{
    note = std::max (0, std::min (127, note)); vel = clampf (vel, 0.f, 1.f);
    lastNoteOn = note;
    const int mode = S.ch (P_vmode);
    if (mode == MODE_POLY)
    {
        for (auto& v : voices)                                    // the same note again: the same voice, retriggered
            if (v.used && ! v.killing && v.note == note)
            {
                v.keyDown = true; v.sustained = false; v.age = ++ageCounter;
                trigger (v, vel, S, true);
                return;
            }
        stealDownTo (std::max (1, std::min (MAX_POLY, S.ch (P_poly))) - 1);
        startVoice (*freeVoice(), note, vel, S);
        return;
    }
    // MONO / LEGATO: one voice, the keys held on a stack (the newest sounds)
    for (int i = 0; i < stackN; ++i) if (stack[i] == note) { std::copy (stack + i + 1, stack + stackN, stack + i); --stackN; break; }
    const bool gateWasOpen = stackN > 0;
    if (stackN < 128) stack[stackN++] = note;
    Voice* mv = monoVoice();
    for (auto& v : voices) if (v.used && ! v.killing && &v != mv) kill (v, .005);     // (left from POLY)
    if (mv == nullptr) { startVoice (*freeVoice(), note, vel, S); return; }
    const double glide = S[P_glide] / 1000.0;
    mv->pitchT = note;
    if (gateWasOpen && glide > 0) mv->glideCoef = tcCoef (glide / 3.0, sr);
    else { mv->pitch = note; mv->glideCoef = 1; }
    mv->note = note; mv->keyDown = true; mv->sustained = false;
    trigger (*mv, vel, S, ! (mode == MODE_LEGATO && gateWasOpen && mv->stage != RELEASE && mv->stage != DONE));
}

void Engine::noteOff (int note, const Snapshot& S) noexcept
{
    const int mode = S.ch (P_vmode);
    if (mode == MODE_POLY)
    {
        for (auto& v : voices)
            if (v.used && ! v.killing && v.keyDown && v.note == note)
            {
                v.keyDown = false;
                if (pedal) v.sustained = true; else release (v, S);
            }
        return;
    }
    bool was = false;
    for (int i = 0; i < stackN; ++i) if (stack[i] == note) { std::copy (stack + i + 1, stack + stackN, stack + i); --stackN; was = true; break; }
    if (! was) return;
    Voice* mv = monoVoice();
    if (mv == nullptr) return;
    if (stackN > 0)
    {
        const int top = stack[stackN - 1];
        if (mv->note != top)                                      // back to the key still held: it glides there (no new attack)
        {
            const double glide = S[P_glide] / 1000.0;
            mv->pitchT = top; mv->note = top;
            if (glide > 0) mv->glideCoef = tcCoef (glide / 3.0, sr); else { mv->pitch = top; mv->glideCoef = 1; }
        }
        return;
    }
    mv->keyDown = false;
    if (pedal) mv->sustained = true; else release (*mv, S);
}

void Engine::sustainPedal (bool down, const Snapshot& S) noexcept
{
    pedal = down;
    if (! down) for (auto& v : voices) if (v.used && ! v.killing && v.sustained && ! v.keyDown) release (v, S);
}

void Engine::allNotesOff (const Snapshot& S) noexcept
{
    stackN = 0; pedal = false;
    for (auto& v : voices) if (v.used && ! v.killing) release (v, S);
}

void Engine::allSoundOff() noexcept
{
    stackN = 0; pedal = false;
    for (auto& v : voices) if (v.used) kill (v, .005);
}

/* ================================================================== settings */
static bool isStructural (int i) noexcept
{
    switch (i)
    {
        case P_a_on: case P_a_wave: case P_a_voices: case P_b_on: case P_b_wave: case P_b_voices:
        case P_sn_on: case P_sub_wave: case P_flt_on: case P_flt_type: case P_lfo_on: case P_lfo_shape: case P_lfo_target: case P_char:
            return true;
        default: return false;
    }
}

void Engine::paramsChanged (const Snapshot& now, const Snapshot& before) noexcept
{
    bool remake = false;
    for (int i = 0; i < P_COUNT; ++i)
    {
        if (now.v[(size_t) i] == before.v[(size_t) i]) continue;
        if (isStructural (i)) remake = true;
        if (i == P_vmode) allNotesOff (now);
        if (i == P_poly && now.ch (P_vmode) == MODE_POLY) stealDownTo (std::max (1, std::min (MAX_POLY, now.ch (P_poly))));
    }
    if (remake) remakeIn = (int) (sr * .03);                    // 30 ms after the last change (a dragged switch settles first)
}

/* a switch changed what the voices are made of: each playing voice hands over to a new one (same note, same envelopes,
   same phases), crossfaded over 20 ms */
void Engine::remakeVoices (const Snapshot& S) noexcept
{
    int list[POOL]; int n = 0;
    for (int i = 0; i < POOL; ++i) if (voices[(size_t) i].used && ! voices[(size_t) i].killing) list[n++] = i;
    for (int k = 0; k < n; ++k)
    {
        Voice& old = voices[(size_t) list[k]];
        Voice* nv = nullptr;
        for (auto& v : voices) if (! v.used) { nv = &v; break; }
        if (nv == nullptr) for (auto& v : voices) if (v.used && v.killing && (nv == nullptr || v.kill < nv->kill)) nv = &v;
        if (nv == nullptr) continue;                              // (no room: this one keeps its old make-up)
        *nv = old;
        configure (*nv, S);
        for (int i = 0; i < nv->nOsc; ++i)                        // the same oscillators keep their phase
            for (int j = 0; j < old.nOsc; ++j)
                if (old.osc[j].src == nv->osc[i].src && old.osc[j].idx == nv->osc[i].idx) { nv->osc[i].ph = old.osc[j].ph; nv->osc[i].gl = old.osc[j].gl; nv->osc[i].gr = old.osc[j].gr; break; }
        for (int f = old.nf; f < 3; ++f) { nv->flt[f][0].reset(); nv->flt[f][1].reset(); }
        if (nv->ch != old.ch) { nv->vhs[0].reset(); nv->vhs[1].reset(); }
        nv->fade = 0; nv->fadeStep = 1.0 / (.02 * sr); nv->fading = true; nv->cFor = -1;
        kill (old, .02);
    }
}

/* ================================================================== sound */
int Engine::activeVoices() const noexcept
{
    int c = 0; for (auto& v : voices) if (v.used && ! v.killing) ++c; return c;
}
bool Engine::anyGate() const noexcept
{
    for (auto& v : voices) if (v.used && ! v.killing && (v.keyDown || v.sustained) && v.stage != RELEASE) return true;
    return false;
}

void Engine::render (const Snapshot& S, float* L, float* R, int n) noexcept
{
    const double bendRange = kBends[std::max (0, std::min (3, S.ch (P_bendr)))];
    const double bendK = tcCoef (.008, sr), vibK = tcCoef (.02, sr), outK = tcCoef (.05, sr);
    const double outT = .5 * dbToGain (S[P_level] + S[P_trim]);
    for (int off = 0; off < n; off += SUB)
    {
        const int len = std::min (SUB, n - off);
        if (remakeIn >= 0 && (remakeIn -= len) <= 0) { remakeIn = -1; remakeVoices (S); }
        // the wheels: bend (8 ms) and the mod wheel's vibrato (5.5 Hz, depth in 20 ms), for all voices
        const double bendT = (double) clampf (wheelBend, -1.f, 1.f) * bendRange + uiBend, vibT = (double) clampf (wheelMod + uiMod, 0.f, 1.f) * 60.0;
        for (int s = 0; s < len; ++s)
        {
            bendSm += (bendT - bendSm) * bendK; vibSm += (vibT - vibSm) * vibK;
            centsBuf[s] = (float) (bendSm * 100.0 + vibSm * std::sin (kTau * vibPh));
            vibPh += 5.5 / sr; if (vibPh >= 1) vibPh -= 1;
        }
        std::fill (bufL, bufL + len, 0.f); std::fill (bufR, bufR + len, 0.f);
        for (auto& v : voices)
        {
            if (! v.used) continue;
            renderVoice (v, S, centsBuf, bufL, bufR, len);
        }
        for (int s = 0; s < len; ++s)
        {
            outGain += (outT - outGain) * outK;
            L[off + s] += (float) (bufL[s] * outGain); R[off + s] += (float) (bufR[s] * outGain);
        }
    }
}

void Engine::renderVoice (Voice& v, const Snapshot& S, const float* centsG, float* L, float* R, int n) noexcept
{
    const double inv = 1.0 / n;
    if (S[P_tune] != v.tuneFor) { v.tuneFor = S[P_tune]; v.hzFor = -1e9; }
    // ---------------------------------------------------------------- per block: the oscillators' levels, pans, pitches, shapes
    double gl1[MAX_OSC], gr1[MAX_OSC];
    for (int i = 0; i < v.nOsc; ++i)
    {
        Osc& o = v.osc[i];
        if (o.src == 2)
        {
            const bool sq = o.wave == 1;
            const double g = S[P_sub_level] / 100.0 * (sq ? .18 : .4);
            gl1[i] = gr1[i] = g;
            o.ratio = S.ch (P_sub_oct) ? .25 : .5;
            o.shp0 = o.shp1 = 0; o.shFrac = 0;
            continue;
        }
        const bool b = o.src == 1;
        const double lvl = S[b ? P_b_level : P_a_level] / 100.0, det = S[b ? P_b_detune : P_a_detune], shape = S[b ? P_b_shape : P_a_shape];
        const double sp = o.cnt > 1 ? (o.idx - (o.cnt - 1) / 2.0) / ((o.cnt - 1) / 2.0) : 0.0;
        const double cents = S[b ? P_b_fine : P_a_fine] + sp * (o.super ? 8 + det * .55 : det * .5);
        double pl, pr; panGains (sp * S[b ? P_b_width : P_a_width] / 100.0, pl, pr);
        const double side = (o.super && o.idx != 3) ? (.3 + shape / 100.0 * .7) : 1.0;
        const double g = lvl * lvl * side / std::sqrt ((double) o.cnt) * .32;
        gl1[i] = g * pl; gr1[i] = g * pr;
        o.ratio = std::exp2 (S[b ? P_b_pitch : P_a_pitch] / 12.0 + cents / 1200.0);
        if (o.super) { o.shp0 = o.shp1 = 0; o.shFrac = 0; }
        else { const double s5 = clampd (shape, 0, 100) / 5.0; o.shp0 = std::min (20, (int) s5); o.shp1 = std::min (20, o.shp0 + 1); o.shFrac = (float) (s5 - o.shp0); }
    }
    // the wavetable level for each oscillator, from the pitch at the start of the block
    int lvA[MAX_OSC], lvB[MAX_OSC]; float wB[MAX_OSC];
    const Wavetables::Level* tA0[MAX_OSC]; const Wavetables::Level* tB0[MAX_OSC]; const Wavetables::Level* tA1[MAX_OSC]; const Wavetables::Level* tB1[MAX_OSC];
    const double hz0 = tuneHz (v.pitch + centsG[0] / 100.0, S);
    for (int i = 0; i < v.nOsc; ++i)
    {
        const Osc& o = v.osc[i];
        Wavetables::pick (hz0 * o.ratio * 1.03, sr, lvA[i], lvB[i], wB[i]);   // (3% headroom for vibrato)
        const auto& T0 = Wavetables::get (o.wave, o.shp0); const auto& T1 = Wavetables::get (o.wave, o.shp1);
        tA0[i] = &T0.level[lvA[i]]; tB0[i] = &T0.level[lvB[i]]; tA1[i] = &T1.level[lvA[i]]; tB1[i] = &T1.level[lvB[i]];
    }

    // ---------------------------------------------------------------- per block: envelopes, filter, drive, LFO settings
    const double decK = tcCoef (S[P_env_a_dec] / 3000.0, sr), relK = tcCoef (S[P_env_a_rel] / 3000.0, sr), sus = S[P_env_a_sus] / 100.0;
    const double fRelK = tcCoef (S[P_env_f_rel] / 3000.0, sr);
    const double keyMul = std::exp2 ((v.note - 52.0) / 12.0 * S[P_flt_key] / 100.0);
    const double cutT = std::log2 (std::max (20.0f, S[P_flt_cutoff])), cutK = tcCoef (.006, sr);
    const double r = S[P_flt_res] / 100.0;
    double kT[3];
    kT[0] = v.ft == 6 ? kFromQ (5 + r * 14) : v.ft == 0 ? kFromDbQ (.7 + r * 12) : v.ft == 1 ? kFromDbQ (.7 + r * 16) : (v.ft == 3 || v.ft == 5) ? kFromQ (.7 + r * 14) : kFromDbQ (.7 + r * 14);
    kT[1] = v.ft == 6 ? kT[0] : kFromDbQ (.7); kT[2] = kT[0];
    for (int k = 0; k < 3; ++k) { v.resK[k] += (kT[k] - v.resK[k]) * .25; if (std::abs (kT[k] - v.resK[k]) < 1e-6) v.resK[k] = kT[k]; }   // (~4 blocks to settle)
    const double drT = 1 + S[P_flt_drive] / 100.0 * 5 + (v.ch == 1 ? .6 : 0);
    const double dr0 = v.driveSm, dr1 = (v.driveSm += (drT - v.driveSm) * .25);
    const double noiseC = S[P_noise_color] / 100.0, noiseG = S[P_noise_level] / 100.0 * .3;
    const double lfoF = v.lfoOn ? lfoHz (S) : 0.0, lfoInc = lfoF / sr;
    const double depth = v.lfoOn ? S[P_lfo_depth] / 100.0 : 0.0;
    const double lfoAmt = v.lfoTarget == 0 ? depth * 120 : v.lfoTarget == 1 ? depth * S[P_flt_cutoff] * .9 : v.lfoTarget == 2 ? depth * 18 : v.lfoTarget == 3 ? depth * .5 : depth;
    const int rndStep = lfoF > 0 ? std::max (1, (int) std::lround (sr / (64.0 * lfoF))) : 1 << 30;
    const double rndK = lfoF > 0 ? 1 - std::pow (.95, lfoF * 4096.0 / sr) : 0;
    const double nyqCut = std::min (18000.0, sr * .49);

    for (int s = 0; s < n; ++s)
    {
        // ---------------------------------------------------------------- modulation
        double lv = 0;
        if (v.lfoOn)
        {
            const double p = v.lfoPh;
            switch (v.lfoShape)
            {
                case 0: lv = std::sin (kTau * p); break;
                case 1: lv = p < .25 ? 4 * p : p < .75 ? 2 - 4 * p : 4 * p - 4; break;
                case 2: { const double q = p + .5; lv = 2 * (q - std::floor (q)) - 1; break; }
                case 3: lv = p < .5 ? 1 : -1; break;
                default:
                    if (--v.rndLeft <= 0) { v.rndLeft = rndStep; v.rndT = v.rng.white(); if (v.lfoShape == 4) v.rndA = v.rndT; }
                    if (v.lfoShape == 5) v.rndA += (v.rndT - v.rndA) * rndK;
                    lv = v.rndA; break;
            }
            v.lfoPh += lfoInc; if (v.lfoPh >= 1) v.lfoPh -= std::floor (v.lfoPh);
            if (v.lfoFade < 1) v.lfoFade = std::min (1.0, v.lfoFade + v.lfoFadeStep);
        }
        const double amt = lfoAmt * v.lfoFade;
        double cents = centsG[s];
        if (v.lfoOn && v.lfoTarget == 0) cents += lv * amt;
        if (v.charRate > 0) { cents += std::sin (kTau * v.charPh) * v.charCents; v.charPh += v.charRate / sr; if (v.charPh >= 1) v.charPh -= 1; }
        v.pitch += (v.pitchT - v.pitch) * v.glideCoef;
        const double semis = v.pitch + cents / 100.0;
        if (semis != v.hzFor) { v.hzFor = semis; v.hzNow = tuneHz (semis, S) / sr; }
        const double hz = v.hzNow;
        const double oddMul = (v.lfoOn && v.lfoTarget == 2) ? std::exp2 (lv * amt / 1200.0) : 1.0;

        // ---------------------------------------------------------------- oscillators
        const double t = (s + 1) * inv;
        double l = 0, rr = 0;
        for (int i = 0; i < v.nOsc; ++i)
        {
            Osc& o = v.osc[i];
            const double gL = o.gl + (gl1[i] - o.gl) * t, gR = o.gr + (gr1[i] - o.gr) * t;
            const double inc = hz * o.ratio * (o.odd ? oddMul : 1.0);
            if (gL != 0 || gR != 0)
            {
                float x = Wavetables::read (*tA0[i], o.ph);
                if (wB[i] > 0) x += wB[i] * (Wavetables::read (*tB0[i], o.ph) - x);
                if (o.shFrac > 1e-4f)
                {
                    float y = Wavetables::read (*tA1[i], o.ph);
                    if (wB[i] > 0) y += wB[i] * (Wavetables::read (*tB1[i], o.ph) - y);
                    x += o.shFrac * (y - x);
                }
                l += x * gL; rr += x * gR;
            }
            o.ph += inc; if (o.ph >= 1) { o.ph -= 1; if (o.ph >= 1) o.ph -= std::floor (o.ph); }
        }
        if (v.noise && noiseG > 0)
        {
            v.noiseL += (v.rng.white() - v.noiseL) * (.04 + noiseC * .96);
            const double nz = v.noiseL * (1.5 - noiseC * .6) * noiseG; l += nz; rr += nz;
        }

        // ---------------------------------------------------------------- drive (the waveshaper's input stops at +-1), 2x oversampled
        {
            const double dr = dr0 + (dr1 - dr0) * t, dn = 1.0 / std::tanh (dr);
            auto shape = [dr, dn] (double x) { return fastTanh (clampd (x, -1, 1) * dr) * dn; };
            l = v.os[0].process (l, shape); rr = v.os[1].process (rr, shape);
        }

        // ---------------------------------------------------------------- filter envelope and filter
        if (! v.fRel)
        {
            if (v.fPt < v.fN)
            {
                v.fT += 1.0 / sr;
                const double t0 = v.fPt == 0 ? 0.0 : v.fPts[v.fPt - 1][0], l0 = v.fPt == 0 ? v.fFrom : v.fPts[v.fPt - 1][1];
                const double t1 = v.fPts[v.fPt][0], l1 = v.fPts[v.fPt][1];
                v.fLevel = l0 + (l1 - l0) * clampd ((v.fT - t0) / std::max (1e-6, t1 - t0), 0, 1);
                if (v.fT >= t1) { v.fLevel = l1; ++v.fPt; }
            }
        }
        else v.fLevel += (0 - v.fLevel) * fRelK;
        if (v.nf > 0)
        {
            v.cutSm += (cutT - v.cutSm) * cutK; if (std::abs (cutT - v.cutSm) < 1e-7) v.cutSm = cutT;
            double f = clampd (std::exp2 (v.cutSm) * keyMul, 20, 18000) * std::exp2 (v.fEnvAmt * 6 * v.fLevel);
            f = clampd (f, 20, nyqCut);
            if (v.lfoOn && v.lfoTarget == 1) f = std::max (20.0, f + lv * amt);
            if (f != v.cFor || v.resK[0] != v.cK)
            {
                v.cFor = f; v.cK = v.resK[0];
                if (v.ft == 6) for (int k = 0; k < 3; ++k) v.coef[k] = Svf::make (vowelF (f, k), v.resK[k], sr);
                else { const double g = Svf::gOf (f, sr); v.coef[0] = Svf::fromG (g, v.resK[0]); v.coef[1] = Svf::fromG (g, v.resK[1]); }
            }
            if (v.ft == 6)
            {
                double yl = 0, yr = 0;
                for (int k = 0; k < 3; ++k)
                {
                    yl += v.flt[k][0].bandpass (v.coef[k], l) * v.vowelG[k]; yr += v.flt[k][1].bandpass (v.coef[k], rr) * v.vowelG[k];
                }
                l = yl; rr = yr;
            }
            else
            {
                const auto& c0 = v.coef[0];
                switch (v.ft)
                {
                    case 0: { const auto& c1 = v.coef[1];
                              l = v.flt[1][0].lowpass (c1, v.flt[0][0].lowpass (c0, l)); rr = v.flt[1][1].lowpass (c1, v.flt[0][1].lowpass (c0, rr)); break; }
                    case 1: case 2: l = v.flt[0][0].lowpass (c0, l); rr = v.flt[0][1].lowpass (c0, rr); break;
                    case 3: l = v.flt[0][0].bandpass (c0, l); rr = v.flt[0][1].bandpass (c0, rr); break;
                    case 4: l = v.flt[0][0].highpass (c0, l); rr = v.flt[0][1].highpass (c0, rr); break;
                    default: l = v.flt[0][0].notch (c0, l); rr = v.flt[0][1].notch (c0, rr); break;
                }
            }
        }

        // ---------------------------------------------------------------- amp envelope, handovers
        switch (v.stage)
        {
            case ATTACK: v.amp += v.attStep; if ((v.attStep >= 0 && v.amp >= v.peak) || (v.attStep < 0 && v.amp <= v.peak)) { v.amp = v.peak; v.stage = DECAY; } break;
            case DECAY: v.amp += (v.peak * sus - v.amp) * decK; break;
            case RELEASE: v.amp += (0 - v.amp) * relK; if (v.amp < 1e-5) { v.amp = 0; v.stage = DONE; } break;
            default: v.amp = 0; break;
        }
        if (v.killing) { v.kill -= v.killStep; if (v.kill <= 0) { v.kill = 0; v.stage = DONE; } }
        if (v.fading) { v.fade += v.fadeStep; if (v.fade >= 1) { v.fade = 1; v.fading = false; } }
        const double a = v.amp * v.kill * v.fade;
        l *= a; rr *= a;

        // ---------------------------------------------------------------- character, LFO volume / pan
        if (v.ch == 2) { l = std::round (clampd (l, -1, 1) * 16) / 16; rr = std::round (clampd (rr, -1, 1) * 16) / 16; }
        else if (v.ch == 3) { l = v.vhs[0].lowpass (vhsC, l); rr = v.vhs[1].lowpass (vhsC, rr); }
        if (v.lfoOn && v.lfoTarget == 3) { const double g = (1 - depth * .5) + lv * amt; l *= g; rr *= g; }
        else if (v.lfoOn && v.lfoTarget == 4)
        {
            const double pan = clampd (lv * amt, -1, 1);
            if (pan <= 0) { const double x = (pan + 1) * kPi / 2, a1 = std::cos (x), a2 = std::sin (x); const double nl = l + rr * a1, nr = rr * a2; l = nl; rr = nr; }
            else { const double x = pan * kPi / 2, a1 = std::cos (x), a2 = std::sin (x); const double nl = l * a1, nr = rr + l * a2; l = nl; rr = nr; }
        }
        L[s] += (float) l; R[s] += (float) rr;
    }
    for (int i = 0; i < v.nOsc; ++i) { v.osc[i].gl = (float) gl1[i]; v.osc[i].gr = (float) gr1[i]; }

    // ---------------------------------------------------------------- done, or broken (a NaN can never be allowed to stay)
    const bool silentHeld = v.stage == DECAY && sus <= 0 && v.amp < 1e-5;
    if (v.stage == DONE || silentHeld) { v.used = false; return; }
    bool bad = ! finite (v.pitch) || ! finite (v.amp) || ! finite (v.fLevel) || ! finite (v.cutSm);
    for (int k = 0; k < 3 && ! bad; ++k) for (int c = 0; c < 2; ++c) if (! finite (v.flt[k][c].ic1) || ! finite (v.flt[k][c].ic2)) bad = true;
    if (bad) { v.used = false; for (auto& f : v.flt) { f[0].reset(); f[1].reset(); } v.os[0].reset(); v.os[1].reset(); }
}
} // namespace obs
