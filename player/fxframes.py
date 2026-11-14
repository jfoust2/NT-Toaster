# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare the frames the Switcher actually showed (from a trace) with the AFX decoder's frames.
Usage: fxframes.py EFFECT TRACE.gz T0 [--out DIR]
Frame k is expected at field T0+2+k (SLOW/FAST). Codes are mapped back to palette indexes."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fxplay, numpy as np
args = sys.argv[1:]; out = None
if '--out' in args: i = args.index('--out'); out = args[i+1]; del args[i:i+2]
eff = fxplay.Effect(args[0]); t0 = int(args[2])
L, O, I = fxplay.load_trace(args[1], t0, t0 + eff.n + 2)
codes_of = {}
for idx, c in enumerate(eff.h['palette']):
    v = int(fxplay.lines_of(np.array([fxplay.colour_of_12bit(c)], dtype=np.uint32))[0])
    codes_of.setdefault(v, idx)
print('palette code->index', codes_of)
inv = np.full(16, -1, dtype=np.int16)
for v, idx in codes_of.items(): inv[v] = idx
xs = eff.xscale
for k in range(1, eff.n - 1):
    field = t0 + 2 + k
    if field not in L: continue
    rows = L[field]
    tr = np.zeros((eff.hh, eff.w), dtype=np.int16)
    for y in range(eff.hh):
        codes = rows[21 + y][1][12:748]
        if xs == 2: codes = codes[::2]
        elif xs == 0.5: codes = np.repeat(codes, 2)
        tr[y, :min(eff.w, len(codes))] = inv[codes[:eff.w]]
    mine = eff.frames[k].astype(np.int16)
    valid = tr >= 0
    diff = (tr != mine) & valid
    nd = int(diff.sum())
    if nd or k % 10 == 0:
        ys, xx = np.nonzero(diff)
        box = (int(xx.min()), int(ys.min()), int(xx.max()), int(ys.max())) if nd else None
        print('frame %2d (field %d): %6d pixels differ%s  unmapped codes %d' % (k, field, nd, '  box %s' % (box,) if box else '', int((~valid).sum())))
        if out and nd:
            from PIL import Image
            os.makedirs(out, exist_ok=True)
            img = np.zeros((eff.hh, eff.w, 3), np.uint8)
            img[..., 0] = (mine * (255 // max(1, (1 << eff.depth) - 1))).clip(0, 255)
            img[..., 1] = (tr.clip(0) * (255 // max(1, (1 << eff.depth) - 1))).clip(0, 255)
            img[diff] = (255, 255, 255)
            Image.fromarray(img).save(os.path.join(out, 'diff-%02d.png' % k))
