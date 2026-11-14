# SPDX-License-Identifier: GPL-3.0-or-later
"""Which decoded AFX frame does each trace field show?  fxwhen.py EFFECT TRACE.gz T0 [NFIELDS]
Prints the best-matching frame per field (exact pixel agreement on the bitmap area)."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fxplay, numpy as np
eff = fxplay.Effect(sys.argv[1]); t0 = int(sys.argv[3]); nf = int(sys.argv[4]) if len(sys.argv) > 4 else eff.n + 12
L, O, I = fxplay.load_trace(sys.argv[2], t0, t0 + nf)
codes_of = {}
for idx, c in enumerate(eff.h['palette']):
    v = int(fxplay.lines_of(np.array([fxplay.colour_of_12bit(c)], dtype=np.uint32))[0]); codes_of.setdefault(v, idx)
inv = np.full(16, -1, dtype=np.int16)
for v, idx in codes_of.items(): inv[v] = idx
vis = min(eff.w, int(736 / eff.xscale))
F = [f[:, :vis].astype(np.int16) for f in eff.frames]
out = []; prev = None
for field in range(t0, t0 + nf):
    if field not in L: continue
    rows = L[field]; tr = np.zeros((eff.hh, vis), dtype=np.int16)
    for y in range(eff.hh):
        c = rows[21 + y][1][12:748]
        if eff.xscale == 2: c = c[::2]
        elif eff.xscale == 0.5: c = np.repeat(c, 2)
        tr[y] = inv[c[:vis]]
    best = max(range(eff.n), key=lambda k: int((F[k] == tr).sum()))
    agree = int((F[best] == tr).sum()) / tr.size
    tag = '' if best == prev else '*'
    out.append('%d:%d%s%s' % (field - t0, best, tag, '' if agree > 0.999 else '(%.3f)' % agree)); prev = best
print('effect %s (%d frames): field offset:frame (* = change, (x) = agreement if not exact)' % (os.path.basename(sys.argv[1]), eff.n))
print(' '.join(out))
