"""OBSIDIAN's plugin face: Content/Faces/obsidian.json + img/, in the same format build_own_amps.py writes.

Layers (render_layers.sh): out/layers/obsidian/{on,ptr}.png + map.json, out/layers/obsidian_pwdn/off.png
(ACTIVE and POWER switched down), and sprite renders for the HIGH/LOW and VOICE switches pointing down and the
CAPTURE selector on II..V. The switches and the selector are dims of the map; their positions are LED-style
sprites (opaque crops with soft edges) over the base face, which shows HIGH, UPPER and position I.
The power hot spot covers ACTIVE, POWER and the lamp (the plugin links them, like the real amp's plugin does).
"""
import json, math, sys
from pathlib import Path
import numpy as np
from PIL import Image
sys.path.insert(0, '/home/claude/extricl4/obsidiansuite/plugin/tools/faces')
from trim import trim, move

HERE = Path('/home/claude/moros')
L = HERE / 'out' / 'layers'
OUT = Path('/home/claude/obsidian_pack/Content/Faces')
AMP = json.loads(Path('/home/claude/obsidian_pack/Content/Amps/obsidian.json').read_text(encoding='utf-8'))
LABELS = ['Gain', 'Bass', 'Mid', 'Treble', 'Level', 'Master', 'Depth', 'Detail']   # what the face shows
SPRITES = {'hl_dn': ('obsidian_hl', 'hl'), 'vo_dn': ('obsidian_vo', 'vo'),
           'sel1': ('obsidian_sel1', 'rig'), 'sel2': ('obsidian_sel2', 'rig'), 'sel3': ('obsidian_sel3', 'rig'), 'sel4': ('obsidian_sel4', 'rig')}
SPEC = json.loads((HERE / 'specs' / 'obsidian.json').read_text())

m = json.loads((L / 'obsidian' / 'map.json').read_text())
kspec = [k for z in SPEC['zones'] for k in z.get('knobs', []) if not k.get('fixed')]
knobs = []
for i, k in enumerate(h for h in m['hot'] if h['kind'] == 'knob'):
    cx, cy = k['px']; hr = math.ceil(k['rpx'] * 1.18) + 2
    x0, y0 = int(math.floor(cx - hr)), int(math.floor(cy - hr)); x1, y1 = int(math.ceil(cx + hr)), int(math.ceil(cy + hr))
    knobs.append(dict(label=LABELS[i], b=[x0, y0, x1 - x0, y1 - y0],
                      o=[round((cx - x0) / (x1 - x0) * 100, 3), round((cy - y0) / (y1 - y0) * 100, 3)],
                      c=[round(cx, 1), round(cy, 1)], r=round(k['rpx'], 1), v=kspec[i].get('v', 0.5)))
assert len(knobs) == len(AMP['map']['knobs']), (len(knobs), len(AMP['map']['knobs']))

def box(h):
    b = h['box']; return [min(b[0], b[2]), min(b[1], b[3]), abs(b[2] - b[0]), abs(b[3] - b[1])]
buttons = {h['id']: [round(v, 1) for v in box(h)] for h in m['hot'] if h['kind'] == 'button'}
sboxes = {h['id']: box(h) for h in m['hot'] if h['kind'] == 'sprite'}

# power: one circle over ACTIVE, POWER and the lamp. Inches -> pixels from the knobs (straight-on camera).
kx = [k['x'] for k in kspec]; kpx = [k['c'][0] for k in knobs]
a_, b_ = np.polyfit(kx, kpx, 1)
lamp = [h for h in m['hot'] if h['kind'] == 'jewel'][0]
tx = [tg['x'] for z in SPEC['zones'] for tg in z.get('toggles', []) if isinstance(tg, dict) and tg.get('id') is None]
x_lo = a_ * min(tx) + b_ - 22; x_hi = lamp['px'][0] + lamp['rpx'] + 6
pcx = (x_lo + x_hi) / 2; R = (x_hi - x_lo) / 2
power = [round(pcx, 1), round(lamp['px'][1], 1), round(R / 1.25, 1)]   # the UI makes the hot circle 1.25x this radius

# sprites: opaque crops of the variant renders, soft at the edges so they melt into the base face
leds, sprite_im = {}, {}
for sid, (variant, hid) in SPRITES.items():
    x, y, w, h = sboxes[hid]; x0, y0, x1, y1 = int(math.floor(x)), int(math.floor(y)), int(math.ceil(x + w)), int(math.ceil(y + h))
    im = Image.open(L / variant / 'spr.png').convert('RGB').crop((x0, y0, x1, y1))
    W_, H_ = im.size; e = 5
    yy, xx = np.mgrid[0:H_, 0:W_]
    d = np.minimum.reduce([xx + .5, W_ - xx - .5, yy + .5, H_ - yy - .5])
    al = np.clip(d / e, 0, 1) ** 1.5
    rgba = np.dstack([np.asarray(im, dtype=np.float32), al * 255])
    sprite_im[sid] = Image.fromarray(np.clip(rgba + .5, 0, 255).astype(np.uint8), 'RGBA')
    leds[sid] = [x0, y0, x1 - x0, y1 - y0]

caps = {k: dict(by=v['by'], rig=v['rig'], name=v['name']) for k, v in AMP['map']['settings'].items()}
face = dict(key='obsidian', name='Obsidian', accent='#4d8cff', based='Omega Ampworks Granophyre (5 capture packs)',
            intro=AMP['description'],
            notes=["CAPTURE (I-V) picks the source. I-III are amp only (your cab section plays), IV and V are full rigs "
                   "(amp and cab, so the plugin's cab is bypassed while they play).",
                   "HIGH/LOW: LOW is the plain amp; HIGH puts a boost pedal in front (tighter, more saturated). "
                   "VOICE with HIGH: UPPER = upper-mid boost (Blower Box / Nephilim Tight), LOWER = low-mid boost (Plumes M2 / Nephilim Beefy).",
                   "II, III and V came as one capture each: their HIGH side uses the boosted captures of I (amp only) or IV (full rig).",
                   "One capture per setting, so Gain drives the input into it. Bass, Mid, Treble, Depth and Detail shape the sound "
                   "around the capture, Level and Master set the volume."],
            W=m['w'], H=m['h'], skins=[dict(id='obsidian', ptrOff=False)], knobs=knobs,
            leds=leds, buttons=buttons, power=power,
            dims=AMP['map']['buttons'], switches=[], caps=caps, gain=AMP['map']['gainKnob'], mid=None, master=None)

bases = {'obsidian_on': Image.open(L / 'obsidian' / 'on.png'), 'obsidian_off': Image.open(L / 'obsidian_pwdn' / 'off.png')}
cut, (dx, dy), (W, H) = trim('obsidian', bases, mask_from=bases['obsidian_on'])   # one outline for both: the dark off render lost its left edge on its own
(OUT / 'img').mkdir(parents=True, exist_ok=True)
imgs = []
for bn, im in cut.items():
    im.save(OUT / 'img' / (bn + '.webp'), 'WEBP', quality=90, method=6); imgs.append(bn + '.webp')
move(face, dx, dy, W, H)
pr = Image.open(L / 'obsidian' / 'ptr.png')
for j, k in enumerate(knobs):
    x0, y0, w, h = k['b'][0] + dx, k['b'][1] + dy, k['b'][2], k['b'][3]
    pr.crop((x0, y0, x0 + w, y0 + h)).save(OUT / 'img' / f'obsidian_k{j}.png', optimize=True); imgs.append(f'obsidian_k{j}.png')
for sid, im in sprite_im.items():
    im.save(OUT / 'img' / f'obsidian_led_{sid}.png', optimize=True); imgs.append(f'obsidian_led_{sid}.png')
face['images'] = imgs
(OUT / 'obsidian.json').write_text(json.dumps(face, ensure_ascii=False, separators=(',', ':')), encoding='utf-8')
print('face', f'{W}x{H}', 'trim', (dx, dy), len(imgs), 'images; power', face['power'], 'buttons', face['buttons'])
