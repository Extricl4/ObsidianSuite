# (Written for the build machine: CAP = the Captures folder, namrun = a small NAM command-line runner, di.f32 = a DI riff.)
"""Fit a boost-pedal model (gain + high-pass + mid peak in front of an amp capture) so that
   base_capture(boost(DI)) sounds like the real boosted capture. Used for CAPTURE II, III and V on HIGH,
   which came without boosted captures.  Output: fit_boost.json"""
import numpy as np, subprocess, json, os, sys
from scipy.signal import lfilter, welch
from scipy.optimize import minimize

SR = 48000
CAP = '/home/claude/extricl4/obsidiansuite/obsidian-amp/Captures/'
NAMES = {'head': 'Head - tonecast.nam', 'bb': 'Head with Blower Box - tonecast.nam', 'pl': 'Head with Plumes M2 - tonecast.nam',
         'kt': 'KT66 412 rig - tonecast.nam', 'ktt': 'KT66 412 rig with Nephilim Tight - tonecast.nam',
         'ktb': 'KT66 412 rig with Nephilim Beefy - tonecast.nam'}
di = np.fromfile('/home/claude/namlab/run/di.f32', dtype=np.float32)[: SR * 6].astype(np.float64)
TMP = '/tmp/fitb'; os.makedirs(TMP, exist_ok=True)

def run(cap, x, tag):
    i, o = f'{TMP}/{tag}_in.f32', f'{TMP}/{tag}_out.f32'
    x.astype(np.float32).tofile(i)
    r = subprocess.run(['/home/claude/namlab/namrun', CAP + NAMES[cap], i, o], capture_output=True, text=True)
    loud = float(r.stdout.split('loud=')[1].split()[0])
    return np.fromfile(o, dtype=np.float32).astype(np.float64) * 10 ** ((-18 - loud) / 20)

def biquad(kind, f, q, gdb=0.0):
    A = 10 ** (gdb / 40); w = 2 * np.pi * f / SR; cw, sw = np.cos(w), np.sin(w); al = sw / (2 * q)
    if kind == 'hp': b = [(1 + cw) / 2, -(1 + cw), (1 + cw) / 2]; a = [1 + al, -2 * cw, 1 - al]
    else: b = [1 + al * A, -2 * cw, 1 - al * A]; a = [1 + al / A, -2 * cw, 1 - al / A]
    return np.array(b) / a[0], np.array(a) / a[0]

def boost(x, p):
    g, hp, pf, pg = p
    b, a = biquad('hp', hp, 0.7); y = lfilter(b, a, x)
    b, a = biquad('pk', pf, 0.9, pg); y = lfilter(b, a, y)
    return y * 10 ** (g / 20)

EDGES = 70 * 2 ** (np.arange(0, 22) / 3)          # third octaves, 70 Hz .. ~8.9 kHz
def bands(y):
    f, P = welch(y, SR, nperseg=8192)
    v = np.array([P[(f >= lo) & (f < lo * 2 ** (1 / 3))].mean() for lo in EDGES])
    v = 10 * np.log10(v + 1e-20)
    return v - v.mean()

def crest(y):  # how squashed it is: peak-to-rms of 20 ms frames, averaged
    fr = y[: len(y) // 960 * 960].reshape(-1, 960); r = np.sqrt((fr ** 2).mean(1)) + 1e-9
    return np.std(20 * np.log10(r[r > r.max() * 0.01]))

BOUNDS = [(0, 20), (40, 450), (450, 2200), (0, 12)]
def fit(base, target, start):
    yt = run(target, di, 't'); bt, ct = bands(yt), crest(yt)
    y0 = run(base, di, 'b0'); d0 = np.sqrt(((bands(y0) - bt) ** 2).mean())
    cache = {}
    def cost(z):
        p = [np.clip(v, lo, hi) for v, (lo, hi) in zip(z, BOUNDS)]
        k = tuple(np.round(p, 2))
        if k in cache: return cache[k]
        y = run(base, boost(di, p), 'c')
        c = np.sqrt(((bands(y) - bt) ** 2).mean()) + 0.5 * abs(crest(y) - ct)
        cache[k] = c; return c
    best = None
    for s in start:
        r = minimize(cost, s, method='Nelder-Mead', options=dict(maxfev=45, xatol=0.5, fatol=0.02,
                     initial_simplex=None))
        if best is None or r.fun < best.fun: best = r
    p = [float(np.clip(v, lo, hi)) for v, (lo, hi) in zip(best.x, BOUNDS)]
    y = run(base, boost(di, p), 'c')
    d1 = np.sqrt(((bands(y) - bt) ** 2).mean())
    print(f'{base}->{target}: no boost {d0:.2f} dB off, fitted {d1:.2f} dB off | gain {p[0]:.1f} dB, HP {p[1]:.0f} Hz, '
          f'peak {p[2]:.0f} Hz {p[3]:+.1f} dB', flush=True)
    return dict(gainDb=round(p[0], 2), hpHz=round(p[1], 1), peakHz=round(p[2], 1), peakDb=round(p[3], 2),
                offBefore=round(d0, 2), offAfter=round(d1, 2))

out = {}
out['ampUpper'] = fit('head', 'bb', [[10, 250, 1200, 4]])
out['ampLower'] = fit('head', 'pl', [[8, 120, 720, 6]])
out['rigUpper'] = fit('kt', 'ktt', [[10, 250, 1200, 4]])
out['rigLower'] = fit('kt', 'ktb', [[8, 110, 750, 5]])
json.dump(out, open('/home/claude/namlab/fit_boost.json', 'w'), indent=1)
print('done')
