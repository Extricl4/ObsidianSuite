/* =============================================================================
   Obsidian Synth · native bridge (the VST3 and the app)
   -----------------------------------------------------------------------------
   The plugin adds this file at the end of index.html. In a plain browser it
   does nothing, so the same page still plays on its own (Web Audio).

   In the plugin the page only shows and edits; the C++ engine plays:
   - every setting goes to the plugin (a host parameter); DAW automation and
     loaded projects come back and move the knobs
   - the on-screen KEYS (and the bend / mod wheels) play the plugin's engine
   - the engine reports what plays (the note display, the MIDI IN light)
   One native function, "obsCall" (Source/PluginEditor.cpp); events: "obs".
   ============================================================================= */
(function () {
'use strict';
const J = window.__JUCE__, K = window.__sirenKit;
if (!J || !J.backend || !K) return;

/* ------------------------------------------------------------ calls */
let nextId = 1;
const waiting = new Map();
J.backend.addEventListener('__juce__complete', ({ promiseId, result }) => {
  const done = waiting.get(promiseId); if (done) { waiting.delete(promiseId); done(result); }
});
function call(cmd, ...args) {
  return new Promise(resolve => {
    const id = 1e6 + nextId++;
    waiting.set(id, resolve);
    try { J.backend.emitEvent('__juce__invoke', { name: 'obsCall', params: [cmd, ...args], resultId: id }); }
    catch (e) { waiting.delete(id); resolve(null); }
    setTimeout(() => { if (waiting.has(id)) { waiting.delete(id); resolve(null); } }, 15000);
  });
}
const send = (cmd, ...args) => { try { J.backend.emitEvent('__juce__invoke', { name: 'obsCall', params: [cmd, ...args], resultId: 0 }); } catch (_) {} };
window.obsidian = { call };                                   // handy from the dev console

/* ------------------------------------------------------------ settings: page -> plugin, plugin -> page */
const known = new Set();
let applying = 0;
function applyValues(vals) {
  applying++;
  try { for (const id in vals) if (K.P[id]) K.set(id, vals[id], 'plugin'); }
  finally { applying--; }
}
K.onChange((id, v, from) => {
  if (applying || from === 'plugin' || !known.has(id)) return;
  send('set', id, v);
});

/* ------------------------------------------------------------ the on-screen KEYS */
const S = window.obsSynth = window.obsSynth || {};
S.noteOut = (m, isOn, vel) => { if (m >= 0 && m <= 127) send('note', m, isOn ? 1 : 0, +vel || .9); };
S.bendOut = st => send('bend', +st || 0);
S.modOut = v => send('mod', +v || 0);
S.levelRoll = target => send('levelRoll', +target || -23.5);

/* ------------------------------------------------------------ the window's errors go to the plugin's log
   (<app data>/Obsidian Synth/log.txt), so a problem inside a DAW can be seen */
let logged = 0;
S.reportError = msg => { if (logged++ < 100) send('log', String(msg).slice(0, 2000)); };
addEventListener('error', e => S.reportError('error: ' + e.message + ' @' + (e.filename || '').split('/').pop() + ':' + e.lineno));
addEventListener('unhandledrejection', e => S.reportError('promise: ' + (e.reason && e.reason.stack || e.reason)));

/* ------------------------------------------------------------ presets: a tile clicked also goes to the plugin, which loads the
   same preset itself (the same list, the same order), so it always reaches the sound whatever happens on the page.
   Only a click: a preset name restored with a project never reloads the preset (that would undo the tweaks saved with it) */
document.addEventListener('click', e => {
  const t = e.target && e.target.closest && e.target.closest('.sy-pr');
  if (t && t.dataset.i != null) send('preset', +t.dataset.i);
}, true);

/* ------------------------------------------------------------ the UI's own small things (the preset's name) */
let lastX = '', ready = false;
setInterval(() => {
  if (!ready) return;
  const x = JSON.stringify({ preset: K.presetName ? K.presetName() : null });
  if (x !== lastX) { lastX = x; send('extras', x); }
}, 1000);

/* ------------------------------------------------------------ from the plugin */
function loadState(st) {
  if (!st) { ready = true; return; }
  (st.ids || []).forEach(id => known.add(id));
  applyValues(st.values || {});
  ready = true;
  try { const x = st.extras ? JSON.parse(st.extras) : null; if (x && x.preset && K.setPresetName) K.setPresetName(x.preset[0], x.preset[1]); } catch (_) {}
  lastX = JSON.stringify({ preset: K.presetName ? K.presetName() : null });
}
J.backend.addEventListener('obs', p => {
  try {
    if (!p) return;
    if (p.state) loadState(p.state);
    if (p.params) applyValues(p.params);
    if (p.live && S.live) S.live({ note: p.live.note, src: p.live.src, level: p.live.level, step: -1 });
    if (p.roll != null && isFinite(p.roll)) K.set('syn.trim', p.roll, 'dice');
    if (Array.isArray(p.preset) && K.setPresetName) K.setPresetName(p.preset[0], p.preset[1]);
  } catch (e) { console.error('[obsidian]', e); }
});
call('hello').then(loadState);
})();
