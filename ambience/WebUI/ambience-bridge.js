/* =============================================================================
   OBSIDIAN AMBIENCE · native bridge
   -----------------------------------------------------------------------------
   The plugin injects this file at the end of obsidian-ambience.html (built by
   ambience/tools/build_ui.py). In a normal browser it does nothing, so the page
   still works on its own (with its small Web Audio preview).

   It talks to the engine through one native function, "ambienceCall"
   (Source/PluginEditor.cpp), with REAL values (dB, %, the choice's index):
       call('ready')                     -> { params: [{ id, value, def }], ui }
       call('setParam', id, value)       the page changed something
       call('beginGesture' | 'endGesture', id)   while a knob is dragged (clean automation)
       call('setUiState', json)          the scene's name and the mood, kept with the project
   and listens to two events:
       'amb:params'  { id: value }       automation / the host / a restored project
       'amb:meters'  { act, ev, root, notes }
   The page's controls all go through the shared kit (window.__sirenKit): its
   set(id, value, from) and onChange(fn(id, value, from)).
   ============================================================================= */
(function () {
'use strict';
const J = window.__JUCE__;
if (!J || !J.backend) return;
window.__OBS_NATIVE__ = true;
function safe(name, fn) { try { return fn(); } catch (e) { console.error('[ambience] ' + name + ':', e); } }

/* ---------------------------------------------------------------- transport */
let nextId = 1;
const waiting = new Map();
J.backend.addEventListener('__juce__complete', ({ promiseId, result }) => {
  const done = waiting.get(promiseId);
  if (done) { waiting.delete(promiseId); done(result); }
});
function linuxResult(r) {        // Linux development builds hand big answers over as a script file (the WebKit pipe is small)
  if (!r || typeof r !== 'object' || !r.__file) return Promise.resolve(r);
  return new Promise(res => { const s = document.createElement('script'); s.src = r.__file;
    s.onload = () => { const v = (window.__ambLinux || {})[r.__file]; delete window.__ambLinux[r.__file]; s.remove(); res(v); };
    s.onerror = () => res(null); document.head.appendChild(s); });
}
function call(cmd, ...args) {
  return new Promise(resolve0 => {
    const resolve = r => linuxResult(r).then(resolve0);
    const id = 1e6 + nextId++;
    waiting.set(id, resolve);
    try { J.backend.emitEvent('__juce__invoke', { name: 'ambienceCall', params: [cmd, ...args], resultId: id }); }
    catch (e) { waiting.delete(id); resolve(null); }
    setTimeout(() => { if (waiting.has(id)) { waiting.delete(id); resolve(null); } }, 20000);
  });
}
const on = (ev, fn) => J.backend.addEventListener(ev, p => safe(ev, () => fn(p)));
window.ambience = { call, on };

/* ---------------------------------------------------------------- start */
function whenReady(fn) {
  const t = setInterval(() => { if (window.__sirenKit && window.__sirenKit.set && window.obsAmbience) { clearInterval(t); fn(); } }, 30);
}
whenReady(async () => {
  const K = window.__sirenKit;
  const st = await call('ready');
  if (!st || !st.params) { console.error('[ambience] no answer from the engine'); return; }
  const ids = new Set();
  // the engine's defaults are the ones that count (double-click, RESET), and its values win
  st.params.forEach(p => { ids.add(p.id); if (K.P[p.id]) K.P[p.id].def = p.def; });
  const apply = vals => { for (const id in vals) if (K.P[id]) safe('set ' + id, () => K.set(id, +vals[id], 'plugin')); };
  const all = {}; st.params.forEach(p => all[p.id] = p.value); apply(all);
  // the page's own state that travels with the project: the scene's name and the mood
  let uiSaved = '';
  safe('ui state', () => {
    if (!st.ui) return;
    const u = JSON.parse(st.ui); uiSaved = st.ui;
    if (u.mood != null) K.set('ui.mood', +u.mood, 'plugin');
    if (u.scene && K.aetherRestore) K.aetherRestore(u.scene);
  });
  const uiNow = () => JSON.stringify({ mood: K.S['ui.mood'], scene: K.aetherState ? K.aetherState() : null });
  setInterval(() => { const u = uiNow(); if (u !== uiSaved) { uiSaved = u; call('setUiState', u); } }, 800);

  /* page -> engine, with gestures while a knob is held */
  let dragging = false; const gesture = new Set();
  document.addEventListener('pointerdown', () => { dragging = true; }, true);
  addEventListener('pointerup', () => { dragging = false; setTimeout(() => { gesture.forEach(id => call('endGesture', id)); gesture.clear(); }, 0); }, true);
  K.onChange((id, v, from) => {
    if (from === 'plugin' || !ids.has(id)) return;
    if (dragging && from === 'ui' && !gesture.has(id)) { gesture.add(id); call('beginGesture', id); }
    call('setParam', id, +K.S[id]);
  });

  /* engine -> page */
  on('amb:params', apply);
  on('amb:meters', m => {
    if (window.obsSynth && window.obsSynth.atmLive) window.obsSynth.atmLive({ act: m.act || [0, 0, 0], ev: m.ev || 0, root: m.root == null ? -1 : m.root });
    if (window.obsAmbience) window.obsAmbience.showNotes(m.notes || []);
  });
  if (window.obsAmbience) window.obsAmbience.redraw();
  call('uiReady');
});
})();
