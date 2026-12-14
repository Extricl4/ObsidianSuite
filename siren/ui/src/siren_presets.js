<script>
/* Obsidian Synth presets: the synth's sound only. No effects on purpose (put your own reverb and delay after it); what the
   effects used to give a sound is played by the synth itself now (an octave by osc B or the SUB, grit by the filter's DRIVE,
   crushing by the 8-BIT character, chorus by WIDTH). Each one has its own amp envelope: slow pads, short plucks, tight bass.
   Mostly leads, by mood: HEAVENLY, BEAUTIFUL, NEUTRAL, EERIE, SCARY; then PADS, KEYS & PLUCKS, BASS and RETRO.
   Each preset lists only what differs from the defaults (ids without "syn.", choices by name).
   shape() writes the FILTER ENVELOPE's points; the fx helpers switch an effect on with its settings.
   TRIM: each one's level in dB, measured on the plugin's engine (siren_trim.js) so they all play about as loud.
   These are our own takes on the kind of sound in the name, not copies of anyone's patch. */
(function () {
const SH = {
  SNAP: [[2, 100], [90, 40]], PLUCK: [[3, 100], [180, 12]], BLOOM: [[650, 100], [1700, 45]], SWELL: [[2200, 100]], RISE: [[4000, 100]],
  OPEN: [[5, 100]], SLOW: [[1200, 100], [3000, 60]], DROP: [[5, 100], [1600, 0]],
  WAH: [[150, 100], [420, 15], [680, 85], [950, 15], [1250, 70], [1650, 25]],
  STEPS: [[5, 100], [500, 100], [510, 45], [1000, 45], [1010, 75], [1500, 75], [1510, 20]],
  PULSE: [[5, 95], [160, 15], [320, 95], [480, 15], [640, 95], [800, 15], [960, 60]],
};
const shape = (name, speed) => { const o = { 'fenv.n': SH[name].length, 'fenv.speed': speed || 100 }; SH[name].forEach(([t, l], i) => { o['fenv.t' + (i + 1)] = t; o['fenv.l' + (i + 1)] = l; }); return o; };
const vib = (depth, fade, rate) => ({ 'lfo.on': 1, 'lfo.shape': 'Sine', 'lfo.target': 'Pitch', 'lfo.depth': depth, 'lfo.fade': fade == null ? 400 : fade, 'lfo.rate': rate || 5.5 });
const solo = { 'b.on': 0, 'sub.level': 0 };
const TRIM = window.OBS_SIREN_TRIM || {};
/* the amp envelope (attack ms, decay ms, sustain %, release ms): by category, then a few of their own */
const AMP = {
  'HEAVENLY': [40, 1500, 90, 1400], 'BEAUTIFUL': [15, 1200, 85, 700], 'NEUTRAL': [3, 700, 85, 250], 'EERIE': [80, 1500, 85, 1200],
  'SCARY': [5, 1000, 90, 600], 'PADS': [600, 2000, 90, 1800], 'KEYS & PLUCKS': [1, 900, 20, 450], 'BASS': [2, 600, 90, 140], 'RETRO': [2, 600, 80, 160],
};
const AMPX = {
  'Celestial Flute': [60, 1500, 90, 900], 'Theremin': [60, 1500, 90, 500], 'Hollow Whisper': [400, 1500, 85, 1500], 'Fog': [500, 2000, 90, 2000],
  'Music Box': [1, 1200, 0, 900], 'Rain Glass': [1, 700, 20, 600], 'Pluck Lead': [2, 800, 60, 300], 'Nightmare': [200, 1500, 90, 900],
  'Hell Bells': [1, 3000, 10, 2000], 'Rising Pad': [1500, 2500, 90, 2200], 'Cathedral': [150, 1000, 100, 1500],
  'Glass Pluck': [1, 600, 0, 400], 'Bells': [1, 2500, 0, 1500], 'Chord Stab': [1, 300, 0, 150], 'E-Keys': [2, 1800, 40, 400],
  'Harp': [1, 1500, 0, 900], 'Step Keys': [2, 1000, 80, 400], 'Acid Bass': [2, 400, 70, 100], 'Sub Bass': [3, 600, 95, 120],
  '8-Bit Hero': [1, 300, 100, 80], 'Chip Lead': [1, 300, 100, 100], 'Arcade Organ': [2, 100, 100, 80],
};
const ampOf = (cat, name) => { const a = AMPX[name] || AMP[cat] || AMP.NEUTRAL; return { 'env.a.att': a[0], 'env.a.dec': a[1], 'env.a.sus': a[2], 'env.a.rel': a[3] }; };
const P = (cat, name, note, v) => ({ cat, name, note, v: Object.assign({}, ampOf (cat, name), v, { trim: TRIM[name] || 0 }) });

window.OBS_SYNTH_PRESETS = [
  /* ---------------------------------------------------------------- HEAVENLY: light, octaves above, endless air */
  P('HEAVENLY', 'Seraph', 'Seven bright saws, wide and airy', { 'a.wave': 'Super', 'a.shape': 60, 'a.detune': 30, 'b.wave': 'Sine', 'b.pitch': 12, 'b.level': 30, 'sub.level': 0,
    'flt.type': 'Lowpass', 'flt.cutoff': 4200, 'flt.env': 15, 'fx.width': 150 }),
  P('HEAVENLY', 'Halo', 'A pure sine with a soft ghost an octave above', { ...solo, 'a.wave': 'Sine', 'a.voices': 3, 'a.detune': 12, 'flt.on': 0, ...vib(8, 700, 5), 'b.on': 1, 'b.wave': 'Sine', 'b.pitch': 12, 'b.level': 36, 'b.voices': 3, 'b.fine': 0, 'b.detune': 12, 'b.shape': 0}),
  P('HEAVENLY', 'Ascension', 'Opens slowly on every chord and keeps climbing', { 'a.wave': 'Super', 'a.shape': 50, 'b.wave': 'Triangle', 'b.pitch': 12, 'b.level': 35, 'flt.cutoff': 400, 'flt.res': 20, 'flt.env': 75,
    ...shape('RISE') }),
  P('HEAVENLY', 'Choir of Light', 'A bright vowel choir, wide and floating', { 'a.voices': 5, 'b.wave': 'Saw', 'b.pitch': 12, 'b.voices': 5, 'b.level': 45, 'flt.type': 'Vowel', 'flt.cutoff': 1400, 'flt.res': 35,
    'flt.env': 25, ...shape('SLOW'), 'fx.width': 130}),
  P('HEAVENLY', 'Glass Angel', 'Crystal triangles with a glassy sparkle two octaves up', { 'a.wave': 'Triangle', 'a.shape': 40, 'b.wave': 'Sine', 'b.pitch': 24, 'b.level': 25, 'sub.level': 0, 'flt.on': 0 }),
  P('HEAVENLY', 'Celestial Flute', 'Breathy sine flute with a gentle vibrato', { ...solo, 'a.wave': 'Sine', 'a.voices': 1, 'noise.level': 8, 'noise.color': 85, 'flt.type': 'Lowpass', 'flt.cutoff': 5000, 'flt.env': 0,
    glide: 90, ...vib(14, 500, 5.6) }),
  P('HEAVENLY', 'Holy Saw', 'A soft, wide saw choir that blooms open', { 'a.wave': 'Super', 'a.shape': 35, 'a.detune': 25, 'flt.type': 'Lowpass', 'flt.cutoff': 2200, 'flt.env': 20, ...shape('BLOOM'), 'fx.width': 140}),
  P('HEAVENLY', 'Gabriel', 'A bright, trumpet-like lead with vibrato', { 'a.detune': 12, 'b.wave': 'Saw', 'b.pitch': 0, 'b.fine': -7, 'b.level': 60, 'flt.type': 'Ladder 12', 'flt.cutoff': 800, 'flt.env': 60,
    ...shape('BLOOM', 220), ...vib(10, 600) }),
  P('HEAVENLY', 'Starlight', 'A narrow pulse that glitters, high and thin', { 'a.wave': 'Pulse', 'a.shape': 75, 'a.pitch': 12, 'b.on': 0, 'flt.type': 'Lowpass', 'flt.cutoff': 6000, 'flt.env': 0, 'fx.width': 170 }),
  P('HEAVENLY', 'Heaven', 'Soft triangles and octave sines, very wide', { 'a.wave': 'Triangle', 'a.voices': 5, 'b.wave': 'Sine', 'b.pitch': 12, 'flt.type': 'Lowpass', 'flt.cutoff': 3000, 'fx.width': 180}),
  /* ---------------------------------------------------------------- BEAUTIFUL: warm, soft, singing */
  P('BEAUTIFUL', 'Velvet', 'A soft, warm saw lead with a slow vibrato', { ...solo, 'a.voices': 3, 'a.detune': 14, 'flt.type': 'Lowpass', 'flt.cutoff': 1600, 'flt.res': 10, 'flt.env': 25, ...shape('BLOOM'),
    glide: 70, ...vib(10, 600), 'fx.width': 130}),
  P('BEAUTIFUL', 'Silk', 'Smooth triangle lead with a sine an octave up', { 'a.wave': 'Triangle', 'a.shape': 25, 'a.voices': 3, 'a.detune': 10, 'b.wave': 'Sine', 'b.pitch': 12, 'b.level': 25, 'flt.on': 0,
    glide: 60, 'fx.width': 130}),
  P('BEAUTIFUL', 'Lullaby', 'A sine that sings softly, like a music box at night', { ...solo, 'a.wave': 'Sine', 'a.voices': 1, 'flt.on': 0, ...vib(12, 800, 5) }),
  P('BEAUTIFUL', 'Golden Hour', 'Warm and glowing, the sun going down', { 'a.wave': 'Super', 'a.shape': 45, 'a.detune': 20, 'b.pitch': 12, 'b.level': 25, 'flt.type': 'Lowpass', 'flt.cutoff': 2600, 'fx.width': 130}),
  P('BEAUTIFUL', 'Nocturne', 'A dark, gentle lead with a slow vibrato', { 'a.wave': 'Triangle', 'a.voices': 3, 'b.wave': 'Sine', 'b.pitch': -12, 'b.level': 40, 'flt.type': 'Lowpass', 'flt.cutoff': 1100,
    ...vib(9, 900, 4.6) }),
  P('BEAUTIFUL', 'Bloom Lead', 'Each chord flowers open, then settles', { 'a.voices': 5, 'a.detune': 18, 'flt.cutoff': 500, 'flt.res': 20, 'flt.env': 65, ...shape('BLOOM'), 'fx.width': 130}),
  P('BEAUTIFUL', 'Rain Glass', 'Glassy, quick drops', { 'a.wave': 'Sine', 'a.shape': 25, 'b.wave': 'Triangle', 'b.pitch': 12, 'b.level': 35, 'flt.type': 'Lowpass', 'flt.cutoff': 900, 'flt.env': 75,
    ...shape('PLUCK', 70) }),
  P('BEAUTIFUL', 'Violin Glide', 'A bowed, gliding lead with a late vibrato', { 'a.detune': 10, 'b.on': 0, 'flt.type': 'Ladder 12', 'flt.cutoff': 1800, 'flt.env': 30, ...shape('SWELL', 250),
    glide: 180, legato: 1, ...vib(16, 700, 5.8) }),
  P('BEAUTIFUL', 'Dream', 'Hazy and soft, like a memory', { 'a.voices': 5, 'a.detune': 18, 'flt.type': 'Lowpass', 'flt.cutoff': 1500, 'flt.env': 30, ...shape('BLOOM'), char: 'VHS', 'fx.width': 130}),
  P('BEAUTIFUL', 'Ocean', 'Slow waves washing in and out', { 'a.wave': 'Super', 'flt.type': 'Lowpass', 'flt.cutoff': 1200, 'lfo.on': 1, 'lfo.target': 'Cutoff', 'lfo.depth': 40, 'lfo.rate': .12, 'fx.width': 130}),
  /* ---------------------------------------------------------------- NEUTRAL: classic synth leads */
  P('NEUTRAL', 'Supersaw Lead', 'The big trance lead: seven saws, wide and bright', { 'a.wave': 'Super', 'a.shape': 75, 'a.detune': 38, 'a.width': 90,
    'b.wave': 'Saw', 'b.pitch': 12, 'b.level': 30, 'b.voices': 3, 'b.detune': 20, 'sub.level': 10, 'flt.cutoff': 5200, 'flt.res': 15, 'flt.env': 25, ...shape('SNAP'),
    glide: 30, 'fx.width': 140}),
  P('NEUTRAL', 'Sync Screamer', 'Hard-sync scream that cuts through everything', { 'a.voices': 1, 'b.wave': 'Saw', 'b.sync': 1, 'b.pitch': 19, 'b.level': 70, 'b.voices': 1,
    'flt.type': 'Ladder 12', 'flt.cutoff': 3500, 'flt.res': 35, 'flt.env': 45, ...shape('SNAP'), ...vib(18, 400), 'flt.drive': 50}),
  P('NEUTRAL', 'Soft Saw Lead', 'Warm, round single saw with a gentle vibrato', { ...solo, 'a.voices': 1, 'flt.type': 'Lowpass', 'flt.cutoff': 1400, 'flt.res': 10, 'flt.env': 30, ...shape('BLOOM'),
    glide: 80, ...vib(12, 600), 'fx.width': 130}),
  P('NEUTRAL', 'Square Lead', 'Hollow square-wave lead, clean and classic', { 'a.wave': 'Pulse', 'a.shape': 0, 'a.voices': 1, 'b.shape': 0, 'b.pitch': 12, 'b.level': 25, 'sub.level': 0,
    'flt.type': 'Lowpass', 'flt.cutoff': 2600, 'flt.res': 20, glide: 50 }),
  P('NEUTRAL', 'Fat Mono Lead', 'Two saws slightly apart through a warm ladder: thick and creamy', { 'a.voices': 1, 'b.wave': 'Saw', 'b.pitch': 0, 'b.fine': 9, 'b.level': 70, 'sub.level': 40,
    'flt.cutoff': 900, 'flt.res': 45, 'flt.drive': 45, 'flt.env': 55, ...shape('SNAP'), glide: 90 }),
  P('NEUTRAL', 'Glide Lead', 'Slides slowly from note to note: liquid', { 'a.voices': 1, 'b.level': 35, glide: 260, legato: 1, 'flt.cutoff': 2200, ...vib(14, 500) }),
  P('NEUTRAL', 'Talkbox Lead', 'A talking lead: the filter shapes vowels on every chord', { 'flt.type': 'Vowel', 'flt.cutoff': 900, 'flt.res': 55, 'flt.env': 70, ...shape('WAH', 80),
    'lfo.on': 1, 'lfo.target': 'Cutoff', 'lfo.depth': 30, 'lfo.rate': .3, 'fx.width': 130}),
  P('NEUTRAL', 'Brass Lead', 'Brassy synth lead that swells open on every chord', { 'a.detune': 15, 'b.wave': 'Saw', 'b.pitch': 0, 'b.fine': -6, 'b.level': 60,
    'flt.type': 'Ladder 12', 'flt.cutoff': 700, 'flt.res': 15, 'flt.env': 65, 'flt.drive': 30, ...shape('BLOOM', 250) }),
  P('NEUTRAL', 'Whistle Lead', 'A pure sine whistle with breath and vibrato', { ...solo, 'a.wave': 'Sine', 'a.voices': 1, 'noise.level': 6, 'noise.color': 80, 'flt.type': 'Lowpass', 'flt.cutoff': 6000, 'flt.env': 0,
    ...vib(15, 500, 5.8), glide: 70 }),
  P('NEUTRAL', 'FM Growl Lead', 'Sines with FM grit: a snarling, growling lead', { 'a.wave': 'Sine', 'a.shape': 65, 'a.voices': 1, 'b.wave': 'Sine', 'b.pitch': 12, 'b.shape': 40, 'b.level': 40,
    'flt.cutoff': 2400, 'flt.res': 25, 'flt.drive': 60}),
  P('NEUTRAL', 'Acid Lead', 'Squelchy acid: high resonance and a bouncing filter', { ...solo, 'a.voices': 1, 'flt.cutoff': 380, 'flt.res': 82, 'flt.drive': 55, 'flt.env': 85, ...shape('PULSE') }),
  P('NEUTRAL', 'Synthwave Lead', 'Neon 80s lead, bright and wide', { 'a.wave': 'Super', 'a.shape': 50, 'a.detune': 22, 'b.pitch': 12, 'b.level': 30, 'flt.type': 'Lowpass', 'flt.cutoff': 3200, 'flt.res': 20, 'fx.width': 130}),
  P('NEUTRAL', 'Fuzz Lead', 'Like a fuzz guitar: hot, gritty and loud', { 'b.wave': 'Saw', 'b.pitch': -12, 'flt.type': 'Ladder 12', 'flt.cutoff': 2800, 'flt.drive': 70, 'fx.width': 140}),
  P('NEUTRAL', 'Octave Lead', 'A bright lead with a ghost an octave above', { 'a.wave': 'Pulse', 'a.shape': 15, 'b.wave': 'Pulse', 'b.shape': 15, 'b.pitch': 12, 'b.fine': 0, 'b.level': 40, 'flt.type': 'Lowpass', 'flt.cutoff': 4200 }),
  P('NEUTRAL', 'Pluck Lead', 'Every chord starts with a bright pluck, then softens', { 'flt.cutoff': 500, 'flt.res': 30, 'flt.env': 75, ...shape('PLUCK') }),
  P('NEUTRAL', 'Nasal Pulse Lead', 'Thin, nasal pulse lead', { 'a.wave': 'Pulse', 'a.shape': 70, 'a.voices': 1, 'b.pitch': 7, 'b.level': 30, 'flt.type': 'Bandpass', 'flt.cutoff': 1400, 'flt.res': 30, 'fx.width': 130}),
  P('NEUTRAL', 'Rave Hoover', 'A huge, wide, slightly sour rave lead', { 'a.wave': 'Super', 'a.shape': 90, 'a.detune': 60, 'b.wave': 'Saw', 'b.pitch': -12, 'b.voices': 5, 'b.detune': 45,
    'flt.type': 'Ladder 12', 'flt.cutoff': 3000, 'flt.drive': 40, 'fx.width': 180}),
  /* ---------------------------------------------------------------- EERIE: unsettling, cold, not quite right */
  P('EERIE', 'Theremin', 'The old sci-fi ghost: sliding sine, wide wobbling vibrato', { ...solo, 'a.wave': 'Sine', 'a.voices': 1, 'flt.on': 0, glide: 320, legato: 1, ...vib(32, 200, 6.2) }),
  P('EERIE', 'Ghost Signal', 'A transmission from nowhere: warbling, detuned and thin', { 'a.wave': 'Triangle', 'a.detune': 35, char: 'VHS', 'fx.width': 130}),
  P('EERIE', 'Hollow Whisper', 'Breath through a narrow filter, rising in the dark', { 'a.wave': 'Sine', 'a.level': 45, 'b.on': 0, 'noise.level': 55, 'noise.color': 60, 'flt.type': 'Bandpass', 'flt.cutoff': 1200, 'flt.res': 55,
    ...vib(6, 0, 0.3) }),
  P('EERIE', 'Séance', 'A vowel that slowly changes its mouth', { 'a.voices': 3, 'a.detune': 25, 'flt.type': 'Vowel', 'flt.cutoff': 500, 'flt.res': 50, 'lfo.on': 1, 'lfo.target': 'Cutoff', 'lfo.shape': 'Drift', 'lfo.depth': 60, 'lfo.rate': .15 }),
  P('EERIE', 'Frozen', 'Cold metal that hangs in the air', { 'a.wave': 'Triangle', 'a.shape': 60, 'b.wave': 'Sine', 'b.pitch': 7, 'b.level': 30, 'flt.on': 0, 'fx.width': 130}),
  P('EERIE', 'Music Box', 'A small, detuned music box', { 'a.wave': 'Triangle', 'a.voices': 3, 'a.detune': 45, 'b.wave': 'Sine', 'b.pitch': 24, 'b.level': 30, 'flt.type': 'Lowpass', 'flt.cutoff': 700, 'flt.env': 80,
    ...shape('PLUCK', 60), char: 'VHS' }),
  P('EERIE', 'Wraith', 'A thin voice with a shadow an octave below', { 'a.wave': 'Sine', 'a.shape': 30, 'a.voices': 3, 'a.detune': 30, 'b.on': 0, 'sn.on': 1, 'sub.level': 36, 'sub.oct': '-1', 'sub.wave': 'Sine', 'fx.width': 130}),
  P('EERIE', 'Lost Radio', 'A melody leaking out of a broken radio', { 'a.wave': 'Pulse', 'a.shape': 40, 'flt.type': 'Bandpass', 'flt.cutoff': 1500, 'flt.res': 35, 'noise.level': 12, char: 'VHS' }),
  P('EERIE', 'Haunted', 'A broken music box in an empty house', { 'a.wave': 'Triangle', 'a.detune': 40, char: 'VHS' }),
  P('EERIE', 'Fog', 'Something moving slowly in thick fog', { 'a.wave': 'Super', 'a.shape': 30, 'flt.cutoff': 300, 'flt.res': 30, 'flt.env': 40, ...shape('SLOW'), 'lfo.on': 1, 'lfo.target': 'Pan', 'lfo.depth': 60, 'lfo.rate': .2 }),
  /* ---------------------------------------------------------------- SCARY: heavy, distorted, wrong */
  P('SCARY', 'Banshee', 'A screaming sync lead, sharp as metal', { 'a.voices': 1, 'b.wave': 'Saw', 'b.sync': 1, 'b.pitch': 24, 'b.level': 75, 'flt.type': 'Ladder 12', 'flt.cutoff': 3000, 'flt.res': 45,
    ...vib(30, 150, 7), 'flt.drive': 31}),
  P('SCARY', 'Demon Lead', 'A lead with a demon singing an octave under it', { 'b.wave': 'Saw', 'b.fine': -12, 'b.level': 60, 'flt.type': 'Vowel', 'flt.cutoff': 700, 'flt.res': 40, 'sn.on': 1, 'sub.level': 56, 'sub.oct': '-1', 'sub.wave': 'Square', 'flt.drive': 55}),
  P('SCARY', 'Hellfire', 'Fuzz and a low octave, burning hot', { 'b.wave': 'Saw', 'b.pitch': -12, 'flt.type': 'Ladder 12', 'flt.cutoff': 2200, 'sn.on': 1, 'sub.level': 40, 'sub.oct': '-1', 'sub.wave': 'Square', 'flt.drive': 80}),
  P('SCARY', 'Doom', 'Crushing: two octaves down and distorted', { 'b.wave': 'Saw', 'b.pitch': -12, 'flt.cutoff': 600, 'sn.on': 1, 'sub.level': 48, 'sub.oct': '-2', 'sub.wave': 'Square', 'flt.drive': 60}),
  P('SCARY', 'Butcher', 'Crushed and distorted, harsh and gritty', { 'a.wave': 'Pulse', 'a.shape': 50, char: '8-bit', 'flt.drive': 50}),
  P('SCARY', 'Possessed', 'A choir speaking in a voice two octaves too low', { 'a.voices': 5, 'a.detune': 35, 'flt.type': 'Vowel', 'flt.cutoff': 500, 'flt.res': 55, 'flt.env': 60, ...shape('WAH', 60), 'sn.on': 1, 'sub.level': 44, 'sub.oct': '-2', 'sub.wave': 'Square'}),
  P('SCARY', 'Nightmare', 'Rises slowly out of the dark, then screams', { 'flt.cutoff': 250, 'flt.res': 60, 'flt.env': 90, ...shape('RISE'), 'sn.on': 1, 'sub.level': 40, 'sub.oct': '-2', 'sub.wave': 'Square', 'flt.drive': 28}),
  P('SCARY', 'Hell Bells', 'Bells from somewhere very deep', { ...solo, 'a.wave': 'Sine', 'a.shape': 70, 'a.voices': 1, 'flt.on': 0, 'sn.on': 1, 'sub.level': 40, 'sub.oct': '-1', 'sub.wave': 'Sine'}),
  P('SCARY', 'Demon Choir', 'A choir of something that should not sing', { 'a.voices': 7, 'a.detune': 45, 'flt.type': 'Vowel', 'flt.cutoff': 400, 'flt.res': 50, 'sn.on': 1, 'sub.level': 56, 'sub.oct': '-1', 'sub.wave': 'Square', 'fx.width': 130}),
  P('SCARY', 'Broken Machine', 'Glitched, rusty and mechanical', { 'a.wave': 'Pulse', 'a.shape': 60, char: '8-bit', 'fx.width': 130}),
  /* ---------------------------------------------------------------- PADS */
  P('PADS', 'Warm Pad', 'Soft warm pad that blooms slowly', { 'a.voices': 5, 'a.detune': 25, 'b.wave': 'Saw', 'b.pitch': 12, 'b.level': 30, 'b.voices': 3, 'flt.type': 'Lowpass', 'flt.cutoff': 900, 'flt.res': 10,
    'flt.env': 40, ...shape('SWELL'), glide: 120, 'fx.width': 130}),
  P('PADS', 'Glass Pad', 'Glassy, bell-like pad', { 'a.wave': 'Triangle', 'a.shape': 50, 'b.wave': 'Sine', 'b.pitch': 24, 'b.level': 30, 'sub.level': 0, 'flt.type': 'Lowpass', 'flt.cutoff': 6000, 'flt.env': 0 }),
  P('PADS', 'Choir Pad', 'An "aah" choir from a vowel filter', { 'a.voices': 5, 'b.wave': 'Saw', 'b.pitch': 12, 'b.voices': 5, 'b.level': 40, 'flt.type': 'Vowel', 'flt.cutoff': 600, 'flt.res': 40, 'flt.env': 30,
    ...shape('SLOW'), 'fx.width': 130}),
  P('PADS', 'Dark Pad', 'Low, murky and huge', { 'b.wave': 'Pulse', 'b.pitch': -12, 'flt.cutoff': 350, 'flt.res': 25, 'flt.env': 20, ...shape('SLOW'), char: 'VHS' }),
  P('PADS', 'Synth Strings', 'Lush, wide synth strings', { 'a.voices': 7, 'a.detune': 30, 'b.on': 0, 'flt.type': 'Lowpass', 'flt.cutoff': 2600, 'flt.env': 20, ...shape('BLOOM'),
    ...vib(6, 900, 5), 'fx.width': 130}),
  P('PADS', 'Rising Pad', 'Opens over four seconds on every chord', { 'a.wave': 'Super', 'a.shape': 60, 'flt.cutoff': 300, 'flt.res': 25, 'flt.env': 70, ...shape('RISE') }),
  P('PADS', 'Wah Pad', 'A pad that talks: opens and closes on each chord', { 'a.voices': 5, 'flt.type': 'Ladder 12', 'flt.cutoff': 500, 'flt.res': 50, 'flt.env': 70, ...shape('WAH'), 'fx.width': 130}),
  P('PADS', 'Aurora', 'Slowly swirling light, wide and endless', { 'a.wave': 'Super', 'a.detune': 40, 'fx.width': 200}),
  P('PADS', 'Cathedral', 'A huge organ-like wall of sound', { 'b.pitch': 12, 'sub.level': 35, 'flt.type': 'Lowpass', 'flt.cutoff': 2000 }),
  /* ---------------------------------------------------------------- KEYS & PLUCKS */
  P('KEYS & PLUCKS', 'Glass Pluck', 'A short, glassy pluck', { 'a.wave': 'Sine', 'a.shape': 30, 'b.wave': 'Triangle', 'b.pitch': 12, 'flt.type': 'Lowpass', 'flt.cutoff': 900, 'flt.env': 80, ...shape('PLUCK') }),
  P('KEYS & PLUCKS', 'Bells', 'Metallic bell tones that ring out', { ...solo, 'a.wave': 'Sine', 'a.shape': 45, 'a.voices': 1, 'b.on': 1, 'b.wave': 'Sine', 'b.pitch': 19, 'b.level': 25, 'flt.on': 0 }),
  P('KEYS & PLUCKS', 'Chord Stab', 'A punchy stab: bright, then shut', { 'a.voices': 5, 'b.wave': 'Saw', 'b.pitch': 12, 'b.voices': 3, 'flt.cutoff': 600, 'flt.env': 90, ...shape('SNAP', 70) }),
  P('KEYS & PLUCKS', 'E-Keys', 'Soft electric-piano-like keys', { 'a.wave': 'Triangle', 'a.shape': 20, 'a.voices': 1, 'b.wave': 'Sine', 'b.pitch': 12, 'b.level': 35, 'flt.type': 'Lowpass', 'flt.cutoff': 2200, 'flt.env': 40,
    ...shape('PLUCK', 60), 'fx.width': 130}),
  P('KEYS & PLUCKS', 'Harp', 'A bright plucked harp', { 'a.wave': 'Pulse', 'a.shape': 50, 'b.on': 0, 'flt.cutoff': 700, 'flt.env': 90, ...shape('PLUCK', 150) }),
  P('KEYS & PLUCKS', 'Step Keys', 'The filter steps in rhythm on every chord', { 'flt.cutoff': 500, 'flt.res': 35, 'flt.env': 70, ...shape('STEPS') }),
  /* ---------------------------------------------------------------- BASS */
  P('BASS', 'Sub Bass', 'Deep, clean, round sub', { ...solo, 'a.wave': 'Sine', 'a.voices': 1, 'sub.level': 60, 'flt.type': 'Lowpass', 'flt.cutoff': 400, 'flt.env': 0 }),
  P('BASS', 'Reese', 'Dark, detuned, rolling bass', { 'a.detune': 30, 'b.wave': 'Saw', 'b.pitch': 0, 'b.fine': -15, 'b.voices': 3, 'b.level': 70, 'flt.cutoff': 500, 'flt.res': 20, 'flt.drive': 40, 'fx.width': 130}),
  P('BASS', 'Acid Bass', 'The squelchy 303-style bass', { ...solo, 'a.voices': 1, 'flt.cutoff': 250, 'flt.res': 85, 'flt.env': 80, 'flt.drive': 60, ...shape('PLUCK') }),
  P('BASS', 'Growl Bass', 'FM growl with grit, heavy and low', { 'a.wave': 'Sine', 'a.shape': 75, 'a.voices': 1, 'b.wave': 'Saw', 'b.pitch': -12, 'b.level': 40, 'flt.cutoff': 800, 'flt.res': 35,
    ...shape('WAH', 140), 'flt.drive': 35}),
  /* ---------------------------------------------------------------- RETRO */
  P('RETRO', '8-Bit Hero', 'Chiptune hero chords', { 'a.wave': 'Pulse', 'a.shape': 0, 'a.voices': 1, 'b.shape': 60, 'b.pitch': 12, 'b.level': 20, 'sub.level': 0, 'flt.on': 0, char: '8-bit', ...vib(25, 400, 6) }),
  P('RETRO', 'Chip Lead', 'Bright 8-bit square lead with a late vibrato', { ...solo, 'a.wave': 'Pulse', 'a.shape': 25, 'a.voices': 1, 'flt.on': 0, char: '8-bit', ...vib(30, 350, 6) }),
  P('RETRO', 'VHS Lead', 'Warbly tape lead, nostalgic and a little seasick', { 'a.detune': 30, 'flt.type': 'Lowpass', 'flt.cutoff': 2000, char: 'VHS', 'fx.width': 130}),
  P('RETRO', 'Lo-Fi Tape', 'Worn cassette warmth', { 'flt.type': 'Lowpass', 'flt.cutoff': 1600, char: 'VHS', 'fx.width': 130}),
  P('RETRO', '80s Poly', 'The classic 80s polysynth', { 'a.detune': 18, 'b.pitch': 0, 'b.fine': 8, 'b.shape': 40, 'flt.type': 'Ladder 12', 'flt.cutoff': 1600, 'flt.env': 45, ...shape('BLOOM', 200), 'fx.width': 130}),
  P('RETRO', 'Arcade Organ', 'A cheap arcade organ with tremolo', { 'a.wave': 'Pulse', 'a.shape': 50, 'a.voices': 1, 'b.shape': 50, 'b.pitch': 12, 'b.level': 50, 'flt.on': 0, char: '8-bit',
    'lfo.on': 1, 'lfo.target': 'Volume', 'lfo.depth': 30, 'lfo.rate': 6 }),
  P('RETRO', 'Sci-Fi', 'Laser-gun science fiction', { 'a.wave': 'Pulse', 'a.shape': 30, 'a.voices': 1, char: '8-bit', 'lfo.shape': 'Saw', 'lfo.on': 1, 'lfo.target': 'Pitch', 'lfo.rate': 2, 'lfo.depth': 50 }),
];
})();
</script>
