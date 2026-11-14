# SPDX-License-Identifier: GPL-3.0-or-later
"""Analyse a trajectory DVE in a 2.0 trace: per field the output rows carrying picture quads, the framestore
line addresses they map to, the source quads the labels name, and the burst registers.
Usage: fxdve.py TRACE.gz T0 T1 [--dump FIELD]   (T0..T1 = fields; --dump prints one field's full map)"""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fxplay, numpy as np
args = sys.argv[1:]; dump = None
if '--dump' in args: i = args.index('--dump'); dump = int(args[i+1]); del args[i:i+2]
path, f0, f1 = args[0], int(args[1]), int(args[2])
L, O, I = fxplay.load_trace(path, f0, f1)
def labels_of(codes):
    """8-bit quad labels from 2-bit codes (I line -> high nibble, B line -> low nibble, pixel 0 = bit 3)."""
    c = codes[12:768].reshape(189, 4)          # quads 3..191 (quads 0-2 are the header area)
    ib = (c >> 3) & 1; bb = (c >> 2) & 1
    w = np.array([8, 4, 2, 1])
    lab = np.full(192, 255, dtype=np.int64)
    lab[3:] = (ib * w).sum(axis=1) * 16 + (bb * w).sum(axis=1)
    return lab
for field in range(f0, f1 + 1):
    if field not in L: continue
    rows = L[field]
    pic_rows = []; info = []
    for y in range(241):
        vpos = 21 + y
        if vpos not in rows: continue
        hdr, codes = rows[vpos]
        lab = labels_of(codes)
        pic = np.nonzero(lab < 192)[0]
        if len(pic):
            Lx = ((hdr[3] >> 12) << 4) | (hdr[2] >> 12)
            pic_rows.append(y); info.append((y, Lx, int(pic.min()), int(pic.max()), int(lab[pic].min()), int(lab[pic].max()), sorted(set(lab[lab >= 192].tolist()))[:4]))
    if not info:
        if field % 10 == 0: print('field %d: no picture quads' % field)
        continue
    y0, y1 = pic_rows[0], pic_rows[-1]
    a, b = info[0], info[-1]
    mid = info[len(info)//2]
    print('field %d: rows %3d..%3d (%3d)  L %3d..%3d  quads x %3d..%3d (%3d wide)  labels %3d..%3d  other codes %s | mid row %d: L=%d x %d..%d lab %d..%d' % (
        field, y0, y1, len(pic_rows), a[1], b[1], a[2], a[3], a[3]-a[2]+1, a[4], b[5], a[6], mid[0], mid[1], mid[2], mid[3], mid[4], mid[5]))
    if dump == field:
        for r in info: print('   row %3d L %3d  quads %3d..%3d labels %3d..%3d' % (r[0], r[1], r[2], r[3], r[4], r[5]))
