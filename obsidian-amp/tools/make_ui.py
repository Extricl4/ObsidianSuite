"""Builds WebUI/index.html (the plugin window) from the amp face in Face/ (obsidian.json + img/).
   One self-contained file: the face images are inside it.        python tools/make_ui.py"""
import base64, json, os

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
F = json.load(open(os.path.join(ROOT, 'Face', 'obsidian.json')))

def uri(name):
    p = os.path.join(ROOT, 'Face', 'img', name)
    mime = 'image/webp' if name.endswith('.webp') else 'image/png'
    return 'data:' + mime + ';base64,' + base64.b64encode(open(p, 'rb').read()).decode()

W, H = F['W'], F['H']
face = dict(W=W, H=H, knobs=[dict(b=k['b'], o=k['o'], c=k['c'], r=k['r']) for k in F['knobs']],
            leds=F['leds'], buttons=F['buttons'], power=F['power'])
imgs = {n: uri(n) for n in sorted(os.listdir(os.path.join(ROOT, 'Face', 'img')))}

PAGE_W = 1180
FACE_H = round(PAGE_W * H / W, 2)
BAR_H = 64
PAGE_H = round(FACE_H + BAR_H)

html = r'''<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>OBSIDIAN</title>
<style>
*{box-sizing:border-box;margin:0;padding:0}
html,body{width:100%;height:100%;background:#0b0b0c;overflow:hidden;user-select:none;-webkit-user-select:none;
  font-family:"Segoe UI",system-ui,-apple-system,"Helvetica Neue",Arial,sans-serif;color:#b9b6bf}
#app{position:absolute;left:0;top:0;width:__PW__px;height:__PH__px;transform-origin:0 0}
#face{position:absolute;left:0;top:0;width:__PW__px;height:__FH__px;overflow:hidden}
#face img{position:absolute;pointer-events:none;-webkit-user-drag:none}
.base{left:0;top:0;width:100%;height:100%;transition:opacity .5s ease}
.spr{opacity:0;transition:opacity .07s linear}
.spr.show{opacity:1}
.hot{position:absolute;background:none;border:0;border-radius:50%;cursor:ns-resize;outline:none;touch-action:none}
.hot.btn{border-radius:8px;cursor:pointer}
.hot:focus-visible{box-shadow:0 0 0 2px rgba(77,140,255,.55)}
.tip{position:absolute;transform:translate(-50%,-135%);padding:4px 9px;border-radius:4px;background:rgba(10,10,12,.92);
  border:1px solid #2a2a30;color:#e6e3ea;font-size:12px;letter-spacing:.08em;white-space:nowrap;pointer-events:none;opacity:0;transition:opacity .12s}
.tip.on{opacity:1}
#bar{position:absolute;left:0;top:__FH__px;width:__PW__px;height:__BH__px;display:flex;align-items:center;gap:18px;padding:0 22px;
  background:linear-gradient(#0e0e10,#09090a);border-top:1px solid #1c1c20}
#read{flex:1;min-width:0;display:flex;flex-direction:column;gap:3px}
#read b{font-weight:600;font-size:13px;letter-spacing:.16em;color:#d8d5dd;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
#read span{font-size:11.5px;letter-spacing:.06em;color:#7e7b86;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
#read .warn{color:#e08a7a}
.pill{height:32px;padding:0 14px;border-radius:16px;border:1px solid #2b2b31;background:#121215;color:#9b98a3;font:inherit;
  font-size:11px;font-weight:600;letter-spacing:.18em;cursor:pointer;display:flex;align-items:center;gap:9px}
.pill i{width:7px;height:7px;border-radius:50%;background:#2c2c33;box-shadow:inset 0 0 0 1px #3a3a42}
.pill.on i{background:#4d8cff;box-shadow:0 0 8px rgba(77,140,255,.7)}
.pill.on{color:#d8d5dd;border-color:#34343c}
.pill.dim{opacity:.45;cursor:default}
.pill:focus-visible{outline:2px solid rgba(77,140,255,.55);outline-offset:2px}
#gear{width:32px;padding:0;justify-content:center;display:none}
#gear.app{display:flex}
#gear svg{width:16px;height:16px;fill:#9b98a3}
#ver{font-size:10px;letter-spacing:.2em;color:#45434b}
</style></head>
<body>
<div id="app">
  <div id="face"></div>
  <div id="bar">
    <div id="read"><b></b><span></span></div>
    <button class="pill" id="cab" data-id="cab" aria-pressed="true" title="The built-in 4x12 cab for the amp-only captures (I, II, III). Turn it off to use your own IR loader after OBSIDIAN."><i></i>CAB</button>
    <button class="pill" id="gear" title="Audio settings (interface, inputs, buffer size)" aria-label="Audio settings"><svg viewBox="0 0 24 24"><path d="M19.4 13a7.5 7.5 0 0 0 0-2l2.1-1.6-2-3.5-2.5 1a7.6 7.6 0 0 0-1.7-1L15 3.3h-4l-.4 2.6a7.6 7.6 0 0 0-1.7 1l-2.5-1-2 3.5L6.6 11a7.5 7.5 0 0 0 0 2l-2.1 1.6 2 3.5 2.5-1c.5.4 1.1.7 1.7 1l.4 2.6h4l.4-2.6c.6-.3 1.2-.6 1.7-1l2.5 1 2-3.5zM13 15.5a3.5 3.5 0 1 1 0-7 3.5 3.5 0 0 1 0 7z" transform="translate(-1 0)"/></svg></button>
    <span id="ver"></span>
  </div>
</div>
<script>
'use strict';
const FACE = __FACE__;
const IMG = __IMGS__;
const PW = __PW__, PH = __PH__;
const KNOBS = ['gain','bass','mid','treble','level','master','depth','detail'];
const LABEL = {gain:'GAIN',bass:'BASS',mid:'MID',treble:'TREBLE',level:'LEVEL',master:'MASTER',depth:'DEPTH',detail:'DETAIL'};
const DEF = {gain:5,bass:5,mid:5,treble:5,level:5,master:5,depth:5,detail:5,capture:0,highlow:0,voice:0,power:1,cab:1};
const S = Object.assign({}, DEF);
const ROMAN = ['I','II','III','IV','V'];
const AMP = ['TONECAST HEAD','DEVYRIFFS EL34','MATTY 6L6 / EL34 COMBO','TONECAST KT66 RIG','HIAGOGTR RIG'];

// ---------------------------------------------------------------- the bridge to the plugin (JUCE native integration)
const host = (() => { try { const J = window.__JUCE__; return J && J.backend ? J.backend : null; } catch (_) { return null; } })();
const calls = new Map(); let nid = 1;
function call(cmd, ...args) {
  return new Promise(res => {
    if (!host) { res(null); return; }
    const id = 1e6 + (nid++); calls.set(id, res);
    try { host.emitEvent('__juce__invoke', {name: 'obsidianCall', params: [cmd, ...args], resultId: id}); }
    catch (_) { calls.delete(id); res(null); }
    setTimeout(() => { if (calls.has(id)) { calls.delete(id); res(null); } }, 15000);
  });
}
function send(cmd, ...args) { if (!host) return; try { host.emitEvent('__juce__invoke', {name: 'obsidianCall', params: [cmd, ...args], resultId: 0}); } catch (_) {} }
const pending = {}; let flushQ = false;
function setParam(id, v) {
  S[id] = v; pending[id] = v; draw();
  if (!flushQ) { flushQ = true; requestAnimationFrame(() => { flushQ = false; const a = []; for (const k in pending) { a.push(k, pending[k]); delete pending[k]; } send('set', a); }); }
}

// ---------------------------------------------------------------- the face
const $ = q => document.querySelector(q);
const faceEl = $('#face');
const pc = (v, t) => (v / t * 100).toFixed(4) + '%';
function build() {
  const W = FACE.W, H = FACE.H; let h = '';
  h += '<img class="base off" src="' + IMG['obsidian_off.webp'] + '" alt=""><img class="base on" src="' + IMG['obsidian_on.webp'] + '" alt="">';
  FACE.knobs.forEach((k, j) => {
    const [x, y, w, hh] = k.b;
    h += '<img class="ptr" data-k="' + j + '" src="' + IMG['obsidian_k' + j + '.png'] + '" alt="" style="left:' + pc(x, W) + ';top:' + pc(y, H) + ';width:' + pc(w, W) + ';height:' + pc(hh, H) + ';transform-origin:' + k.o[0] + '% ' + k.o[1] + '%">';
  });
  for (const id in FACE.leds) { const [x, y, w, hh] = FACE.leds[id]; h += '<img class="spr" data-l="' + id + '" src="' + IMG['obsidian_led_' + id + '.png'] + '" alt="" style="left:' + pc(x, W) + ';top:' + pc(y, H) + ';width:' + pc(w, W) + ';height:' + pc(hh, H) + '">'; }
  FACE.knobs.forEach((k, j) => { const r = k.r * 1.15, id = KNOBS[j];
    h += '<button class="hot" data-id="' + id + '" role="slider" aria-label="' + LABEL[id] + '" aria-valuemin="0" aria-valuemax="10" aria-valuenow="5" style="left:' + pc(k.c[0] - r, W) + ';top:' + pc(k.c[1] - r, H) + ';width:' + pc(2 * r, W) + ';height:' + pc(2 * r, H) + '"></button>'; });
  const B = FACE.buttons, btn = (b, id, label) => { const [x, y, w, hh] = B[b];
    h += '<button class="hot btn" data-id="' + id + '" aria-label="' + label + '" style="left:' + pc(x - 6, W) + ';top:' + pc(y - 6, H) + ';width:' + pc(w + 12, W) + ';height:' + pc(hh + 12, H) + '"></button>'; };
  btn('hl', 'highlow', 'HIGH / LOW'); btn('vo', 'voice', 'VOICE'); btn('rig', 'capture', 'CAPTURE');
  const [px, py, pr] = FACE.power, R = pr * 1.25;
  h += '<button class="hot btn" data-id="power" aria-label="POWER" style="border-radius:50%;left:' + pc(px - R, W) + ';top:' + pc(py - R, H) + ';width:' + pc(2 * R, W) + ';height:' + pc(2 * R, H) + '"></button>';
  h += '<div class="tip"></div>';
  faceEl.innerHTML = h;
  wire();
}

const tipEl = () => $('.tip');
function tip(id, keep) {
  const j = KNOBS.indexOf(id), k = FACE.knobs[j], t = tipEl();
  t.textContent = LABEL[id] + '  ' + S[id].toFixed(1);
  t.style.left = pc(k.c[0], FACE.W); t.style.top = pc(k.c[1] - k.r, FACE.H); t.classList.add('on');
  clearTimeout(tip.t); if (!keep) tip.t = setTimeout(() => t.classList.remove('on'), 800);
}
const clamp = (v, a, b) => Math.max(a, Math.min(b, v));
function wire() {
  document.querySelectorAll('.hot[role=slider]').forEach(b => {
    const id = b.dataset.id; let y0 = 0, v0 = 0, pid = null;
    b.title = LABEL[id] + ' · drag up or down (Shift: fine), double-click: back to 5';
    b.addEventListener('pointerdown', e => { if (e.button !== 0) return; pid = e.pointerId; b.setPointerCapture(pid); y0 = e.clientY; v0 = S[id]; send('begin', id); tip(id, true); e.preventDefault(); });
    b.addEventListener('pointermove', e => { if (pid !== e.pointerId) return; const sc = scale(); setParam(id, Math.round(clamp(v0 + (y0 - e.clientY) / sc / (e.shiftKey ? 900 : 230) * 10, 0, 10) * 100) / 100); tip(id, true); });
    const end = e => { if (pid !== e.pointerId) return; pid = null; send('end', id); tip(id); };
    b.addEventListener('pointerup', end); b.addEventListener('pointercancel', end);
    b.addEventListener('wheel', e => { e.preventDefault(); send('begin', id); setParam(id, Math.round(clamp(S[id] - Math.sign(e.deltaY) * (e.shiftKey ? .05 : .25), 0, 10) * 100) / 100); send('end', id); tip(id); }, {passive: false});
    b.addEventListener('dblclick', () => { send('begin', id); setParam(id, DEF[id]); send('end', id); tip(id); });
    b.addEventListener('keydown', e => { const d = {ArrowUp: .1, ArrowRight: .1, ArrowDown: -.1, ArrowLeft: -.1, PageUp: 1, PageDown: -1}[e.key];
      if (d === undefined) return; e.preventDefault(); setParam(id, Math.round(clamp(S[id] + d, 0, 10) * 100) / 100); tip(id); });
  });
  const flip = id => { send('begin', id); setParam(id, S[id] ? 0 : 1); send('end', id); };
  const btn = id => document.querySelector('.hot[data-id="' + id + '"]');
  btn('highlow').addEventListener('click', () => flip('highlow'));
  btn('voice').addEventListener('click', () => flip('voice'));
  btn('power').addEventListener('click', () => flip('power'));
  const cap = btn('capture');
  const step = d => { send('begin', 'capture'); setParam('capture', (S.capture + d + 5) % 5); send('end', 'capture'); };
  cap.addEventListener('click', e => step(e.shiftKey ? -1 : 1));
  cap.addEventListener('contextmenu', e => { e.preventDefault(); step(-1); });
  cap.addEventListener('wheel', e => { e.preventDefault(); const v = clamp(S.capture - Math.sign(e.deltaY), 0, 4); if (v !== S.capture) { send('begin', 'capture'); setParam('capture', v); send('end', 'capture'); } }, {passive: false});
  cap.title = 'CAPTURE: click for the next, right-click (or Shift-click) for the one before';
  btn('highlow').title = 'HIGH / LOW: HIGH puts a boost in front of the amp';
  btn('voice').title = 'VOICE: UPPER or LOWER mids';
  btn('power').title = 'POWER: amp on / off (off passes your dry guitar)';
  $('#cab').addEventListener('click', () => flip('cab'));
  $('#gear').addEventListener('click', () => send('audioSettings'));
}

// ---------------------------------------------------------------- what the amp shows
function describe() {
  const c = S.capture, hi = !S.highlow, up = !S.voice, rig = c >= 3;
  let boost;
  if (!hi) boost = 'LOW · no boost · ' + (up ? 'UPPER: as captured' : 'LOWER: fuller low mids');
  else if (c === 0) boost = 'HIGH · ' + (up ? 'UPPER: + Blower Box (captured)' : 'LOWER: + Plumes M2 (captured)');
  else if (c === 3) boost = 'HIGH · ' + (up ? 'UPPER: + Nephilim Tight (captured)' : 'LOWER: + Nephilim Beefy (captured)');
  else if (c === 4) boost = 'HIGH · ' + (up ? 'UPPER: boost modelled on the Nephilim Tight' : 'LOWER: boost modelled on the Nephilim Beefy');
  else boost = 'HIGH · ' + (up ? 'UPPER: boost modelled on the Blower Box' : 'LOWER: boost modelled on the Plumes M2');
  const cab = rig ? 'full rig: its own 4x12 is in the capture' : (S.cab ? 'amp only + built-in Mesa 4x12' : 'amp only, no cab: add your own IR after OBSIDIAN');
  return ['CAPTURE ' + ROMAN[c] + '  ·  ' + AMP[c], boost + '   ·   ' + cab];
}
let problem = '';
function draw() {
  const on = !!S.power;
  const baseOn = document.querySelector('.base.on');
  if (baseOn.classList.contains('lit')) baseOn.style.transition = on ? 'opacity 1.6s cubic-bezier(.6,0,.3,1)' : 'opacity .6s ease-out';   // warms up slowly, dies fast
  baseOn.style.opacity = on ? 1 : 0;
  document.querySelectorAll('.ptr').forEach(im => { im.style.transform = 'rotate(' + ((S[KNOBS[+im.dataset.k]] / 10 - .5) * 270).toFixed(2) + 'deg)'; });
  const lit = new Set();
  if (S.highlow) lit.add('hl_dn');
  if (S.voice) lit.add('vo_dn');
  if (S.capture > 0) lit.add('sel' + S.capture);
  document.querySelectorAll('.spr').forEach(im => im.classList.toggle('show', lit.has(im.dataset.l)));
  KNOBS.forEach(id => { const b = document.querySelector('.hot[data-id="' + id + '"]'); b.setAttribute('aria-valuenow', S[id].toFixed(1)); b.setAttribute('aria-valuetext', LABEL[id] + ' ' + S[id].toFixed(1)); });
  const set = (id, pressed, text) => { const b = document.querySelector('.hot[data-id="' + id + '"]'); b.setAttribute('aria-pressed', pressed ? 'true' : 'false'); if (text) b.setAttribute('aria-label', text); };
  set('highlow', !!S.highlow, 'HIGH / LOW: ' + (S.highlow ? 'LOW' : 'HIGH'));
  set('voice', !!S.voice, 'VOICE: ' + (S.voice ? 'LOWER' : 'UPPER'));
  set('power', on, 'POWER: ' + (on ? 'ON' : 'OFF'));
  set('capture', S.capture > 0, 'CAPTURE: ' + ROMAN[S.capture]);
  const cab = $('#cab'), rig = S.capture >= 3;
  cab.classList.toggle('on', !!S.cab); cab.classList.toggle('dim', rig); cab.setAttribute('aria-pressed', S.cab ? 'true' : 'false');
  const [a, b] = describe();
  const ra = $('#read b'), rb = $('#read span');
  const ta = on ? a : 'AMP OFF', tb = problem ? problem : (on ? b : 'your dry guitar passes straight through');
  if (ra.textContent !== ta) ra.textContent = ta;
  if (rb.textContent !== tb) rb.textContent = tb;
  rb.classList.toggle('warn', !!problem);
}
function fromHost(m) {
  if (!m) return;
  const st = m.state;
  if (st) {
    if (st.params) Object.assign(S, st.params);
    if (typeof st.app === 'boolean') $('#gear').classList.toggle('app', st.app);
    if (typeof st.problem === 'string') problem = st.problem ? 'Not loaded: ' + st.problem.split('\n')[0] : '';
    if (st.version) $('#ver').textContent = 'v' + st.version;
  }
  if (m.params) for (const k in m.params) if (!(k in pending)) S[k] = m.params[k];
  if (st || m.params) draw();
}

// ---------------------------------------------------------------- size: the page scales to the window
function scale() { return Math.min(innerWidth / PW, innerHeight / PH); }
function fit() { const s = scale(), app = $('#app'); app.style.transform = 'scale(' + s + ')';
  app.style.left = Math.max(0, (innerWidth - PW * s) / 2) + 'px'; app.style.top = Math.max(0, (innerHeight - PH * s) / 2) + 'px'; }
addEventListener('resize', fit);

build(); fit(); draw();
requestAnimationFrame(() => document.querySelector('.base.on').classList.add('lit'));
if (host) {
  host.addEventListener('__juce__complete', r => { const f = r && calls.get(r.promiseId); if (f) { calls.delete(r.promiseId); f(r.result); } });
  host.addEventListener('obs', m => { try { fromHost(m); } catch (e) { console.error('[obsidian]', e); } });
  call('hello').then(st => fromHost({state: st || {}}));
}
window.__obsidian = {S, draw, fromHost};
</script>
</body></html>
'''
html = (html.replace('__FACE__', json.dumps(face, separators=(',', ':')))
            .replace('__IMGS__', json.dumps(imgs, separators=(',', ':')))
            .replace('__PW__', str(PAGE_W)).replace('__PH__', str(PAGE_H))
            .replace('__FH__', str(FACE_H)).replace('__BH__', str(BAR_H)))
out = os.path.join(ROOT, 'WebUI', 'index.html')
open(out, 'w', encoding='utf-8').write(html)
print('wrote', out, f'{len(html) / 1024:.0f} KB', f'page {PAGE_W}x{PAGE_H} (face {FACE_H})')
