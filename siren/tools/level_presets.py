#!/usr/bin/env python3
"""Obsidian Synth: measures every preset on the plugin's own engine and writes their level trims (ui/src/siren_trim.js),
so they all play about as loud, then the test's copy of the presets (Tests/presets.json) and the plugin's programs
(Source/FactoryPresets.inc). Run after changing a preset.

    python3 tools/level_presets.py <SynthTest executable>

The level of a preset: the loudest 400 ms of a held C4 and of a held C3-E3-G3 triad, averaged in dB (SynthTest --levels).
Each trim moves its preset to the median of all of them."""
import json, os, statistics, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(HERE, 'ui', 'src')
exe = sys.argv[1]
tmp = tempfile.mkdtemp()
subprocess.run(['node', os.path.join(HERE, 'tools', 'resolve_presets.js'), SRC, os.path.join(tmp, 'p.json')], check=True)
# measure with every trim at 0
d = json.load(open(os.path.join(tmp, 'p.json')))
for p in d['presets']: p['v']['syn.trim'] = 0
json.dump(d, open(os.path.join(tmp, 'p0.json'), 'w'))
subprocess.run([exe, '--levels', os.path.join(tmp, 'p0.json'), os.path.join(tmp, 'lv.json')], check=True)
lv = json.load(open(os.path.join(tmp, 'lv.json')))
med = statistics.median(lv.values())
trim = {p['name']: max(-24.0, min(24.0, round(2 * (med - lv[p['name']])) / 2)) for p in d['presets']}
open(os.path.join(SRC, 'siren_trim.js'), 'w', encoding='utf-8').write(
    '<script>\n/* each preset\'s level trim in dB: measured on the plugin\'s engine (tools/level_presets.py), the loudest 400 ms of a held\n'
    '   note and of a held triad, matched to the median of all presets (%d presets) */\nwindow.OBS_SIREN_TRIM = %s;\n</script>\n'
    % (len(trim), json.dumps(trim, ensure_ascii=False)))
subprocess.run(['node', os.path.join(HERE, 'tools', 'resolve_presets.js'), SRC, os.path.join(HERE, 'Tests', 'presets.json')], check=True)
subprocess.run([sys.executable, os.path.join(HERE, 'tools', 'gen_presets.py')], check=True)   # and the plugin's programs
print('median %.1f dB; trims from %+.1f to %+.1f dB' % (med, min(trim.values()), max(trim.values())))
