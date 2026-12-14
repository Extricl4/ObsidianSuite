#!/usr/bin/env python3
"""Builds ambience/WebUI/obsidian-ambience.html: Obsidian Ambience's window.

    python ambience/tools/build_ui.py

It is the shared Obsidian page (ui/src, built by ui/src/build.py into ui/obsidian-demo.html) with
window.OBS_AMBIENCE set before its scripts run (aether.js then builds the Ambience variant: VOICE,
CHARACTER, MIDI), opened on the AETHER page, with everything else hidden, and an Obsidian title bar
(the gem, OBSIDIAN | AMBIENCE, what MIDI is playing, KEY and SCALE). Fonts and the grain are inlined,
so it is one file. In a browser it still plays its small Web Audio preview; in the plugin
ambience-bridge.js (injected by the editor) connects it to the engine.
"""
import base64, os, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
UI = ROOT / 'ui'
OUT = ROOT / 'ambience' / 'WebUI' / 'obsidian-ambience.html'

subprocess.run([sys.executable, str(UI / 'src' / 'build.py')], check=True, stdout=subprocess.DEVNULL)
src = (UI / 'obsidian-demo.html').read_text(encoding='utf-8')
b64 = lambda p: base64.b64encode(Path(p).read_bytes()).decode()
src = src.replace('url(grain.png)', 'url(data:image/png;base64,' + b64(UI / 'grain.png') + ')')

GEM = ('<svg aria-hidden="true" width="%d" height="%d" viewBox="0 0 30 32" style="flex:none;overflow:visible;filter:drop-shadow(0 0 %dpx rgba(243,234,216,.32)) drop-shadow(0 1px 1px rgba(0,0,0,.6))">'
       '<path d="M15 0L0 16h15z" style="fill:rgb(190,184,170)"/><path d="M15 0l15 16H15z" style="fill:rgb(243,234,216)"/>'
       '<path d="M0 16l15 16V16z" style="fill:rgb(70,68,64)"/><path d="M30 16L15 32V16z" style="fill:rgb(120,116,108)"/>'
       '<path d="M15 .6L.8 16" style="stroke:rgb(255,250,240);stroke-width:.7;opacity:.55;fill:none"/><path d="M15 .6l14.2 15.4" style="stroke:rgb(255,252,244);stroke-width:.7;opacity:.7;fill:none"/></svg>')
FONTS = ''.join("@font-face{font-family:'Cinzel';font-weight:%s;src:url(data:font/woff2;base64,%s) format('woff2');}" % (w, b64(UI / 'fonts' / ('cinzel-%s.woff2' % w))) for w in ('500', '700'))
VERSION = (ROOT / 'ambience' / 'VERSION').read_text().strip()

CSS = FONTS + r'''
html,body{background:#0b0b0c !important;margin:0 !important;padding:0 !important;overflow:hidden !important;display:block !important;min-height:0 !important}
#app{position:absolute !important;left:0;top:0;transform-origin:0 0;border-radius:0 !important;box-shadow:none !important}
.page[data-page=SYNTH] .sy-page{display:none !important}
#ob-bar{flex:none;height:54px;display:grid;grid-template-columns:1fr auto 1fr;align-items:center;padding:0 26px;background:linear-gradient(#1a1a1d,#121214);box-shadow:inset 0 -1px 0 rgba(255,255,255,.06),0 10px 24px rgba(0,0,0,.55);position:relative;z-index:2;user-select:none}
#ob-bar .brand{display:flex;align-items:center;gap:12px}
#ob-bar .brand b{font-size:14px;font-weight:600;letter-spacing:.32em;color:#e9e6df}
#ob-bar .brand i{width:1px;height:18px;background:rgba(255,255,255,.16)}
#ob-bar .brand u{text-decoration:none;font-family:'Cinzel',serif;font-size:14px;font-weight:500;letter-spacing:.42em;color:#b9b4a8}
#ob-bar .mid{display:flex;align-items:center;gap:10px}
#ob-bar .midi,#ob-bar .pill{display:flex;align-items:center;gap:10px;height:30px;padding:0 14px;border-radius:9px;background:#0a0a0b;box-shadow:inset 0 2px 6px rgba(0,0,0,.9),0 1px 0 rgba(255,255,255,.07);font-size:10px;font-weight:600;letter-spacing:.2em;color:#8d8d93}
#ob-bar .midi em{width:6px;height:6px;border-radius:50%;background:#2c2c31;transition:background .08s,box-shadow .08s}
#ob-bar .midi em.on{background:var(--accent);box-shadow:0 0 8px var(--accent)}
#ob-bar .midi span{min-width:150px;color:#e9e6df;letter-spacing:.14em;font-variant-numeric:tabular-nums;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
#ob-bar .pill{cursor:pointer;border:none;font-family:inherit}
#ob-bar .pill span{color:#e9e6df;letter-spacing:.12em;min-width:28px;text-align:left}
#ob-bar .pill:hover span{color:#fff}
#ob-bar .pill.dim span{color:#6f6f76}
#ob-bar .right{display:flex;justify-content:flex-end;align-items:center;gap:14px;font-size:10px;font-weight:600;letter-spacing:.16em;color:#6f6f76}
'''

JS = r'''
(function(){
  var NN=['C','C#','D','D#','E','F','F#','G','G#','A','A#','B'];
  var SCALES=['MAJOR','MINOR','DORIAN','PHRYGIAN','HARM MINOR','PENTATONIC','BLUES'];
  var H=0;
  function fitAmb(){ var app=document.getElementById('app'); if(!app||!H) return; var s=Math.min(innerWidth/1360, innerHeight/H); app.style.transform='scale('+s+')'; }
  function go(){
    var K=window.__sirenKit||{};
    var tab=[].slice.call(document.querySelectorAll('button')).find(function(b){return b.textContent.trim()==='SYNTH';}); if(tab) tab.click();
    if(window.obsSynth&&obsSynth.showPage) obsSynth.showPage('aether');
    var app=document.getElementById('app'), pages=document.getElementById('pages');
    [].slice.call(app.children).forEach(function(c){ if(c!==pages) c.style.display='none'; });
    var bar=document.createElement('div'); bar.id='ob-bar';
    bar.innerHTML='<div class="brand">%GEM%<b>OBSIDIAN</b><i></i><u>AMBIENCE</u></div>'+
      '<div class="mid"><button class="pill" data-k="key" title="KEY: the drone’s key when it isn’t playing MIDI, and the key the melodic sounds (chimes, harp, shimmer...) play in. Click: next, right-click: back"><b>KEY</b><span></span></button>'+
      '<div class="midi" title="The keys you are playing (piano roll or MIDI keyboard)"><em></em>MIDI<span>—</span></div>'+
      '<button class="pill" data-k="scale" title="SCALE for the melodic sounds. Click: next, right-click: back"><b>SCALE</b><span></span></button></div>'+
      '<div class="right"><span>VST3 · v%VERSION%</span>%GEMS%</div>';
    app.insertBefore(bar,pages);
    var midiSpan=bar.querySelector('.midi span'), midiDot=bar.querySelector('.midi em');
    var keyB=bar.querySelector('[data-k=key]'), scB=bar.querySelector('[data-k=scale]');
    function drawPills(){ var S=K.S||{}; keyB.querySelector('span').textContent=NN[Math.round(S['syn.key']||0)]||'E';
      scB.querySelector('span').textContent=SCALES[Math.round(S['syn.scale']||0)]||'MINOR';
      var midi=K.on&&K.on('atm.drn.follow'); keyB.classList.toggle('dim',!!midi); }
    function step(id,n,d){ if(!K.set) return; var v=(Math.round(K.S[id]||0)+d+n)%n; K.set(id,v,'ui'); drawPills(); }
    keyB.addEventListener('click',function(){step('syn.key',12,1);}); keyB.addEventListener('contextmenu',function(e){e.preventDefault();step('syn.key',12,-1);});
    scB.addEventListener('click',function(){step('syn.scale',7,1);}); scB.addEventListener('contextmenu',function(e){e.preventDefault();step('syn.scale',7,-1);});
    keyB.addEventListener('wheel',function(e){e.preventDefault();step('syn.key',12,e.deltaY<0?1:-1);},{passive:false});
    scB.addEventListener('wheel',function(e){e.preventDefault();step('syn.scale',7,e.deltaY<0?1:-1);},{passive:false});
    if(K.onChange) K.onChange(function(id){ if(id==='syn.key'||id==='syn.scale'||id==='atm.drn.follow') drawPills(); });
    drawPills();
    window.obsAmbience={ showNotes:function(ns){ ns=ns||[]; midiDot.classList.toggle('on',ns.length>0);
        midiSpan.textContent=ns.length?ns.map(function(n){return NN[n%12]+(Math.floor(n/12)-1);}).join(' · '):'—'; }, redraw:drawPills };
    var dev=document.querySelector('.page[data-page=SYNTH] .sy-dev');
    pages.style.flex='none'; pages.style.height=(Math.ceil(dev.getBoundingClientRect().height/ (parseFloat((app.style.transform.match(/scale\(([\d.]+)/)||[0,1])[1])||1))+14)+'px';
    app.style.height='auto';
    H=Math.ceil(app.offsetHeight);
    window.__ambHeight=H;
    if(!window.__JUCE__){ try{ if(K.set) K.set('atm.on',1,'ui'); }catch(e){} }
    addEventListener('resize',fitAmb); fitAmb(); setTimeout(fitAmb,50);
    document.title='Obsidian Ambience';
    if(window.__ambReady) window.__ambReady();
  }
  if(document.readyState==='complete') setTimeout(go,30); else addEventListener('load',function(){setTimeout(go,30);});
})();
'''
JS = JS.replace('%GEM%', GEM % (20, 21, 5)).replace('%GEMS%', GEM % (14, 15, 3)).replace('%VERSION%', VERSION)
head = '<script>window.OBS_AMBIENCE=1;</script>'
i = src.find('<head>'); assert i >= 0
src = src[:i + 6] + head + src[i + 6:]
inj = '<style id="ob-ambience">' + CSS + '</style><script>' + JS + '</script>'
j = src.rfind('</body>')
src = src[:j] + inj + src[j:] if j > 0 else src + inj
OUT.write_text(src, encoding='utf-8')
print('wrote', OUT, len(src))
