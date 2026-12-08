"""OBSIDIAN (Moros v2): handle-less, real Granophyre front panel + a CAPTURE selector (I-V) for the 9 captures.
Writes /home/claude/moros/specs/obsidian*.json and /home/claude/moros/art/obsidian_*.png (render with render/head.py)."""
import json, sys, os
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

V = '/home/claude/extricl4/obsidiansuite/visuals'
sys.path.insert(0, V + '/tools')
os.chdir('/home/claude/moros')
from panel_art import panel, font, spaced

W, D, H = 24.0, 10.0, 9.8
B = 0.55
IW = W - 2 * B; AW = IW - 0.1
PANEL = (B, 3.35)           # control panel
UPPER = (3.35, H - B)       # honed stone face with the badge
KZ = 1.8                    # control row
LBL = KZ + 0.92             # one baseline for every label
BL = [0.3, 0.55, 1.0]       # Moros blue
COL = (206, 209, 216, 255)
PX = 120

# ---------------- real Granophyre front panel, left to right ----------------
BIG, SMALL = 0.5, 0.4
KN = [  # x, r, label, value
    (-8.8, BIG, 'GAIN', 0.7),
    (-5.85, SMALL, 'BASS', 0.55), (-4.55, SMALL, 'MID', 0.45), (-3.25, SMALL, 'TREBLE', 0.6),
    (-1.65, BIG, 'LEVEL', 0.5),
    (1.35, BIG, 'MASTER', 0.4),
    (2.9, SMALL, 'DEPTH', 0.55), (4.2, SMALL, 'DETAIL', 0.45),
]
TG = [  # x, label, top position, bottom position, click id (None = follows the power)
    (-7.3, 'HIGH / LOW', 'HIGH', 'LOW', 'hl'),
    (-0.15, 'VOICE', 'UPPER', 'LOWER', 'vo'),
    (7.7, 'ACTIVE', 'ON', 'STBY', None),
    (8.9, 'POWER', 'ON', 'OFF', None),
]
JACK_X = -10.4
LAMP_X = 10.0
SEL_X, SEL_R = 6.0, 0.42
SEL_V = [0.25, 0.375, 0.5, 0.625, 0.75]          # I..V, ~34 degrees apart
SEL_N = ['I', 'II', 'III', 'IV', 'V']
NAME = 'OBSIDIAN'
knobs = [dict(x=x, z=KZ, r=r, v=v, shape='pro', mat='bakelite', ptr='white', dial='lines') for (x, r, lab, v) in KN]

def lower_extra(d, P, col):
    import math
    f = font('mich', 15); fs = font('mich', 10); fb = font('mich', 13); fn = font('mich', 12)
    y = P(0, LBL)[1]
    for (x, r, lab, v) in KN:
        spaced(d, (P(x, 0)[0], y), lab, f, col, 3)
    for (x, lab, top, bot, tid) in TG:
        spaced(d, (P(x, 0)[0], y), lab, f if len(lab) < 9 else fb, col, 3 if len(lab) < 9 else 2)
        spaced(d, P(x, KZ + 0.5), top, fs, col, 1)
        spaced(d, P(x, KZ - 0.5), bot, fs, col, 1)
    spaced(d, (P(JACK_X, 0)[0], y), 'INPUT', f, col, 3)
    spaced(d, (P(SEL_X, 0)[0], y), 'CAPTURE', f, col, 3)
    # numerals around the selector, at the pointer angles
    cx, cy = P(SEL_X, KZ)
    for v, t in zip(SEL_V, SEL_N):
        a = math.radians(225 - 270 * v); rr = (SEL_R + 0.3) * PX
        d.text((cx + math.cos(a) * rr, cy - math.sin(a) * rr), t, font=fn, fill=col, anchor='mm')
        r0, r1 = (SEL_R * 0.98 + 0.06) * PX, (SEL_R * 0.98 + 0.15) * PX
        d.line([(cx + math.cos(a) * r0, cy - math.sin(a) * r0), (cx + math.cos(a) * r1, cy - math.sin(a) * r1)], fill=col, width=2)
    yl = P(0, LBL - 0.2)[1]
    for (a_, b_) in ((-6.45, -2.65), (2.35, 4.75)):
        x0, x1 = P(a_, 0)[0], P(b_, 0)[0]
        d.line([(x0, yl + 8), (x0, yl), (x1, yl), (x1, yl + 8)], fill=(col[0], col[1], col[2], 150), width=2)
    # one thin line along the control row, through the middle of every control, with a gap around each
    # (clear of the knob tick rings, the switch nuts, the jack and the lamp)
    # (it passes between the tick marks: none sit on the horizontal)
    GAP = 0.09
    stops = [(JACK_X, 0.3)] + [(x, r * 1.06 + 0.03) for (x, r, lab, v) in KN] + \
            [(x, 0.19) for (x, lab, top, bot, tid) in TG] + [(SEL_X, 0.5), (LAMP_X, 0.32)]
    stops.sort()
    yk = P(0, KZ)[1]
    xa = -AW / 2 + 0.4
    for (sx, sr) in stops + [(AW / 2 - 0.4 + 10, 10)]:
        xb = sx - sr - GAP
        if xb - xa > 0.12:
            d.line([(P(xa, 0)[0], yk), (P(xb, 0)[0], yk)], fill=(col[0], col[1], col[2], 135), width=2)
        xa = sx + sr + GAP

spec = {'size': [W, D, H], 'border': B}
panel('art/obsidian_panel.png', spec, PANEL, knobs, face='mich', col=COL, size=15, dial='lines', tick_len=0.07,
      extra=lower_extra, spacing=3)

# ---------------- upper plate: horizontal ribs across the whole plate (3D heightmap) ----------------
za, zb = UPPER
PW, PH = IW - 0.04, zb - za            # relief() uses IW-0.04 wide
BX, BZ = -8.3, (za + zb) / 2           # badge centre
PPI_H = 200
hw, hh = int(PW * PPI_H), int(PH * PPI_H)
xs = (np.arange(hw) + 0.5) / PPI_H - PW / 2
zs = zb - (np.arange(hh) + 0.5) / PPI_H
X, Z = np.meshgrid(xs, zs)
DX, DZ = X - BX, Z - BZ
rng = np.random.default_rng(11)
RIB = 0.1                               # rib spacing (in), same as the pinstripes Emil liked
ph = ((Z - za) / RIB) % 1.0
rib = (0.5 + 0.5 * np.cos(2 * np.pi * ph)) ** 0.6     # rounded tops, narrower dark valleys
h = 0.48 + 0.075 * rib
cut = np.zeros_like(X)
# square frame groove around the badge, and a border groove inset from the plate edge
FS = 1.45
cheb = np.maximum(np.abs(DX), np.abs(DZ))
edge = np.minimum.reduce([X + PW / 2, PW / 2 - X, Z - za, zb - Z])
dfr = np.abs(cheb - FS)
cut = np.maximum(cut, np.clip(1 - dfr / 0.045, 0, 1))
inside_frame = cheb < FS
h[inside_frame] = 0.42
cut = np.maximum(cut, np.clip(1 - np.abs(edge - 0.28) / 0.04, 0, 1))
h[edge < 0.28] = 0.62                                              # flat rim outside the border line
h = h * (1 - cut) + 0.04 * cut
# fine grain
grain = np.asarray(Image.fromarray((rng.random((hh, hw)) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.0)), dtype=np.float32) / 255
h = np.clip(h + 0.006 * (grain - 0.5), 0, 1)
print('height range', float(h.min()), float(h.max()))
Image.fromarray((h * 65535).astype(np.uint16)).save('art/obsidian_plate_h.png')

# ---------------- nameplate: a raised plate with raised letters (heightmap, like the badge) ----------------
NP = dict(x=9.5, z=4.07, w=2.7, h=0.5)
PPN = 300
nw, nh = int(NP['w'] * PPN), int(NP['h'] * PPN)
plate = Image.new('L', (nw, nh), 0); dp = ImageDraw.Draw(plate)
dp.rounded_rectangle([6, 6, nw - 7, nh - 7], radius=int(0.06 * PPN), fill=255)
pa = np.asarray(plate.filter(ImageFilter.GaussianBlur(3)), dtype=np.float32) / 255
txt = Image.new('L', (nw, nh), 0); dt = ImageDraw.Draw(txt)
fnp = font('mich', 62); sp_ = 22
tw = sum(dt.textlength(c, font=fnp) for c in NAME) + sp_ * (len(NAME) - 1)
print('nameplate text', round(tw / PPN, 2), 'in of', NP['w'])
x = (nw - tw) / 2
for c in NAME:
    dt.text((x, nh / 2 + 2), c, font=fnp, fill=255, anchor='lm'); x += dt.textlength(c, font=fnp) + sp_
ta = np.asarray(txt.filter(ImageFilter.GaussianBlur(1.2)), dtype=np.float32) / 255
hn = pa * 0.55 + ta * pa * 0.45
Image.fromarray((np.clip(hn, 0, 1) * 65535).astype(np.uint16)).save('art/obsidian_name_h.png')

# ---------------- spec ----------------
def make(hl_down=False, vo_down=False, pw_down=False, sel=0):
    tg = []
    for (x, lab, top, bot, tid) in TG:
        down = (tid == 'hl' and hl_down) or (tid == 'vo' and vo_down) or (tid is None and pw_down)
        tg.append(dict(x=x, z=KZ, down=down, id=tid))
    sel_knob = dict(x=SEL_X, z=KZ, r=SEL_R, v=SEL_V[sel], shape='chicken', detail=True, mat='bakelite', ptr='white', fixed=True, id='rig')
    lower = {
        'type': 'panel', 'z': list(PANEL), 'art': 'art/obsidian_panel.png', 'artemis': 0.12,
        'color': [0.011, 0.011, 0.013], 'metal': 0.6, 'rough': 0.4, 'bump': ['brush', 90, 0.012], 'aniso': 0.3,
        'rails': [dict(z=PANEL[1] - 0.04, r=0.045, dy=-0.01, len=IW - 0.12, mat='silver')],
        'knobs': knobs + [sel_knob],
        'jacks': [[JACK_X, KZ, 'jack']],
        'toggles': tg,
        'jewels': [dict(x=LAMP_X, z=KZ, color=BL, r=0.24, strength=26, id='power')],
    }
    upper = {
        'type': 'relief', 'z': list(UPPER), 'height': 'art/obsidian_plate_h.png', 'depth': 0.45, 'res': 110,
        'color': [0.05, 0.05, 0.056], 'low': [0.004, 0.004, 0.005], 'lo_at': 0.1, 'hi_at': 0.3,
        'rough': 0.42, 'metal': 0.45, 'grain': [260, 0.02],
        'graze': [dict(color=[0.85, 0.9, 1.0], energy=60, tilt=-22, out=1.0, top=0.45)],
        'plates': [dict(height='art/moros_badge_h.png', x=BX, z=BZ, w=2.2, h=2.2, depth=0.26, res=120, lift=0.12,
                        color=[0.74, 0.75, 0.78], low=[0.02, 0.02, 0.022], lo_at=0.32, hi_at=0.75, metal=0.55, metal_hi=1.0, rough=0.24),
                   dict(height='art/obsidian_name_h.png', x=NP['x'], z=NP['z'], w=NP['w'], h=NP['h'], depth=0.1, res=200, lift=0.33,
                        color=[0.78, 0.79, 0.82], low=[0.03, 0.03, 0.034], lo_at=0.6, hi_at=0.8, metal=0.6, metal_hi=1.0, rough=0.25)],
    }
    return {
        'size': [W, D, H], 'border': B, 'recess': 0.8, 'bevel': 0.22, 'front_inset': 0.38,
        'rimcolor': [0.75, 0.82, 1.0], 'toggle_style': 'pro',
        'body': {'color': [0.012, 0.012, 0.014], 'rough': 0.62, 'bump': ['leather', 40, 0.55]},
        'zones': [upper, lower],
    }

V_ = {'obsidian': make(), 'obsidian_pwdn': make(pw_down=True), 'obsidian_hl': make(hl_down=True), 'obsidian_vo': make(vo_down=True)}
for i in range(1, 5): V_[f'obsidian_sel{i}'] = make(sel=i)
for k, v in V_.items(): json.dump(v, open(f'specs/{k}.json', 'w'), indent=1)
print('ok obsidian specs:', ', '.join(V_))
