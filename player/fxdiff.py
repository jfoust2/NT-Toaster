# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare two field scripts line by line (header words and card codes), optionally remapping the
first one's buses, to check that a script recorded on one pair of inputs reproduces what the Switcher
sends on another pair.

Usage: fxdiff.py A.fxs B.fxs [--remap-a MAIN,PREV]
The run parts are aligned on their first header burst. Header words are compared on bits 15..8
(bits 7..0 are bitmap pixels under the sprite, which follow the codes)."""
import sys, os
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fxs

def burst_index(fields, start):
    for k in range(start, len(fields)):
        n = sum(1 for vpos, h, rec in fields[k] if 21 <= vpos <= 26 and (h[0] >> 12) in fxs.ELH_TOP)
        if n >= 3: return k
    return None

def remap_stream(fields, m, gen):
    """Apply the bus map to a whole script: mux nibbles in EH1/EH2, and latch source codes while a
    fader bus is in latch mode (tracked from the EH2 words as they pass)."""
    out = []; latch = False
    lut = np.arange(16, dtype=np.uint8)
    for src, dst in m.items(): lut[1 | (src << 1)] = 1 | (dst << 1)
    for lines in fields:
        nl = []
        for vpos, h, rec in lines:
            idx = fxs.ELH_TOP.get(h[0] >> 12)
            codes = fxs.expand(rec)
            if idx is None:
                if latch and gen == 0: codes = lut[codes]
            else:
                if idx == 2:
                    am, bm = (h[0] >> 8) & 0xF, (h[2] >> 8) & 0xF
                    latch = (am == 0xF) or (bm == 0xF)
                h = fxs.remap_header(h, idx, m)
            nl.append((vpos, h, codes))
        out.append(nl)
    return out

def plain(fields):
    return [[(vpos, h, fxs.expand(rec)) for vpos, h, rec in lines] for lines in fields]

def main():
    args = sys.argv[1:]; remap = None
    if '--remap-a' in args:
        i = args.index('--remap-a'); remap = tuple(int(x) for x in args[i + 1].split(',')); del args[i:i + 2]
    ga, ma, fa = fxs.load(args[0]); gb, mb, fb = fxs.load(args[1])
    sa, sb = int(ma.get('select_fields', 0)), int(mb.get('select_fields', 0))
    if remap:
        m = {int(ma['main']) - 1: remap[0] - 1, int(ma['prev']) - 1: remap[1] - 1}
        A = remap_stream(fa, m, ga)
    else:
        A = plain(fa)
    B = plain(fb)
    ba, bb = burst_index(A, sa), burst_index(B, sb)
    if ba is None or bb is None:
        print('%s: no header burst in a run part (a %s, b %s)' % (os.path.basename(args[0]), ba, bb)); return 2
    n = min(len(A) - ba, len(B) - bb)
    bad_fields = 0; bad_lines = 0; total_lines = 0; first = None
    for k in range(-min(ba - sa, bb - sb), n):
        la, lb = A[ba + k], B[bb + k]
        fb_bad = 0
        for (va, ha, ca), (vb, hb, cb) in zip(la, lb):
            total_lines += 1
            same = va == vb and tuple(x & 0xFF00 for x in ha) == tuple(x & 0xFF00 for x in hb) and np.array_equal(ca, cb)
            if not same:
                fb_bad += 1
                if first is None: first = (k, va, ha, hb, int(np.count_nonzero(ca != cb)))
        if fb_bad: bad_fields += 1; bad_lines += fb_bad
    sel = 'select parts %d/%d fields' % (sa, sb)
    print('%-30s vs %-30s run fields compared %d, fields differing %d, lines differing %d/%d  (%s)' % (
        os.path.basename(args[0]), os.path.basename(args[1]), n, bad_fields, bad_lines, total_lines, sel))
    if first:
        k, v, ha, hb, nd = first
        print('    first difference: run burst%+d vpos %d  headers %04X/%04X/%04X/%04X vs %04X/%04X/%04X/%04X, %d codes differ' % (k, v, *ha, *hb, nd))
    return 1 if bad_lines else 0

if __name__ == '__main__':
    sys.exit(main())
