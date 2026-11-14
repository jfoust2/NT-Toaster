# SPDX-License-Identifier: GPL-3.0-or-later
"""Check the bus rewrite of the C player: an effect recorded on inputs 1/2, played with the buses on other
inputs, must give the pictures of the same effect recorded on those inputs.

Usage: fxremapcheck.py DIR_12 DIR_OTHER MAIN PREV [--cut]
For every script name present in both folders: card A plays DIR_12's script with the buses rewritten to
MAIN,PREV; card B plays DIR_OTHER's script as recorded. Both cards get the same four test pictures and the
same lead-in (DIR_OTHER's _cut.fxs when there is one). Program and Preview are compared frame by frame
over the common length, aligning the two recordings on their first Program change."""
import sys, os, ctypes, zlib
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fxs3
d12, dxx, main, prev = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
lib = fxs3.card_lib()
lib.tc_fx_generation.argtypes = [ctypes.c_void_p]; lib.tc_fx_generation.restype = ctypes.c_int
lib.tc_fx_select_fields.argtypes = [ctypes.c_void_p]; lib.tc_fx_select_fields.restype = ctypes.c_int

def pictures():
    pics = []
    yy, xx = np.mgrid[0:480, 0:752]
    for n in range(4):
        r = ((xx * (n + 1)) // 3) & 255; g = ((yy * (n + 2)) // 2) & 255; b = ((xx + yy) * (4 - n) // 4 + 60 * n) & 255
        pics.append(np.ascontiguousarray((r | (g << 8) | (b << 16) | 0xFF000000).astype(np.uint32)))
    return pics
PICS = pictures()

def run(path, m, p, cut, skip=0):
    fx = lib.tc_fx_load_file(path.encode('mbcs'))
    gen = lib.tc_fx_generation(fx)
    c = lib.tc_card_create(gen)
    for n in range(4): lib.tc_card_set_input(c, n, PICS[n].ctypes.data)
    if cut:
        cf = lib.tc_fx_load_file(cut.encode('mbcs'))
        for k in range(lib.tc_fx_fields(cf)): lib.tc_fx_play_field(cf, k, c, main, prev)
        lib.tc_fx_free(cf)
    out = []
    for k in range(lib.tc_fx_select_fields(fx) + skip, lib.tc_fx_fields(fx)):     # skip = 1: the other field pairing
        if lib.tc_fx_play_field(fx, k, c, m, p) == 1:
            out.append((fxs3.crc_pic(lib.tc_card_program(c)), fxs3.crc_pic(lib.tc_card_preview(c))))
    lib.tc_card_destroy(c); lib.tc_fx_free(fx)
    return out

cut = os.path.join(dxx, '_cut.fxs'); cut = cut if os.path.exists(cut) else None
cut12 = os.path.join(d12, '_cut.fxs')
names = sorted(f for f in os.listdir(dxx) if f.endswith('.fxs') and not f.startswith('_') and os.path.exists(os.path.join(d12, f)))
total = bad = 0
for f in names:
    a = run(os.path.join(d12, f), main, prev, cut)          # recorded on 1/2, buses rewritten
    def first_change(seq): return next((i for i in range(1, len(seq)) if seq[i][0] != seq[0][0]), 0)
    best = None
    for skip in (0, 1):                                     # the recordings may start on different fields of a frame
        b = run(os.path.join(dxx, f), 0, 0, cut, skip)      # recorded on the other inputs, as is
        for shift in range(-3, 4):                          # ... and a frame or two apart
            ia, ib = first_change(a), first_change(b) + shift
            s = min(ia, ib); ia -= s; ib -= s
            if ib < 0: continue
            n = min(len(a) - ia, len(b) - ib)
            if n <= 0: continue
            okp = sum(a[ia + k][0] == b[ib + k][0] for k in range(n)); okv = sum(a[ia + k][1] == b[ib + k][1] for k in range(n))
            if best is None or okp + okv > best[0] + best[1]: best = (okp, okv, n, shift)
    okp, okv, n, shift = best
    total += 1; bad += (okp < n or okv < n)
    print('%-34s frames %3d  Program %3d  Preview %3d  %s' % (f, n, okp, okv, 'same' if okp == n and okv == n else 'DIFFERENT (shift %d)' % shift))
if cut and os.path.exists(cut12):
    a = run(cut12, main, prev, None); b = run(cut, 0, 0, None)
    n = min(len(a), len(b)); tail = range(n - 6, n)
    print('%-34s last frames: Program %s  Preview %s' % ('_cut.fxs', 'same' if all(a[k][0] == b[k][0] for k in tail) else 'DIFFERENT', 'same' if all(a[k][1] == b[k][1] for k in tail) else 'DIFFERENT'))
print('%d effects compared, %d differ' % (total, bad))
