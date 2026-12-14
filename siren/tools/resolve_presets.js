// Obsidian Synth: the presets (ui/src/siren_presets.js) as full syn.* values, choices as indexes, the way loadPreset applies them.
//   node tools/resolve_presets.js ui/src out.json
global.window = {}; const fs = require('fs'), dir = process.argv[2];
const strip = f => fs.readFileSync(f, 'utf8').replace(/^<script>/, '').replace(/<\/script>\s*$/, '');
eval(strip(dir + '/siren_trim.js')); eval(strip(dir + '/siren_presets.js'));
const src = fs.readFileSync(dir + '/synth.js', 'utf8'); const m = /const DEFS = (\[.*?\n\]);/s.exec(src);
const DEFS = eval(m[1]); const D = {}; DEFS.forEach(d => D[d[0]] = d);
const defaults = {}; DEFS.forEach(d => { if (d[0].startsWith('syn.')) defaults[d[0]] = d[4]; });
const val = (id, v) => { const d = D[id]; if (!d) return undefined; if (d[1] === 'choice' && typeof v === 'string') { const i = d[5].split('|').findIndex(o => o.toLowerCase() === v.toLowerCase()); if (i < 0) throw new Error(id + ': no choice ' + v); return i; } return +v; };
const out = window.OBS_SYNTH_PRESETS.map(p => { const v = Object.assign({}, defaults); for (const k in p.v) { const x = val('syn.' + k, p.v[k]); if (x !== undefined) v['syn.' + k] = x; } return { name: p.name, cat: p.cat, v }; });
fs.writeFileSync(process.argv[3], JSON.stringify({ presets: out, defaults }));
console.log(out.length, 'presets');
