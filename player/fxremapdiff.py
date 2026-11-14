# SPDX-License-Identifier: GPL-3.0-or-later
"""Show where a bus-rewritten effect differs from the same effect recorded on other inputs (see fxremapcheck.py).

Usage: fxremapdiff.py DIR_12 DIR_OTHER MAIN PREV [NAME.fxs ...] [--out DIR]
Prints, per effect, which Program frames differ and how many pixels; saves side-by-side pictures
(rewritten | recorded | difference) of the worst frames to --out (default C:/claude/toaster/work/remap)."""
import sys, os, ctypes
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fxs3
from PIL import Image
args = sys.argv[1:]
out = r'C:\claude\toaster\work\remap'
if '--out' in args:
    i = args.index('--out'); out = args[i + 1]; del args[i:i + 2]
d12, dxx, main, prev = args[0], args[1], int(args[2]), int(args[3])
names = args[4:] or sorted(f for f in os.listdir(dxx) if f.endswith('.fxs') and not f.startswith('_') and os.path.exists(os.path.join(d12, f)))
lib = fxs3.card_lib()
lib.tc_fx_generation.argtypes = [ctypes.c_void_p]; lib.tc_fx_generation.restype = ctypes.c_int
lib.tc_fx_select_fields.argtypes = [ctypes.c_void_p]; lib.tc_fx_select_fields.restype = ctypes.c_int
yy, xx = np.mgrid[0:480, 0:752]
PICS = [np.ascontiguousarray((((xx * (n + 1)) // 3 & 255) | (((yy * (n + 2)) // 2 & 255) << 8) | ((((xx + yy) * (4 - n) // 4 + 60 * n) & 255) << 16) | 0xFF000000).astype(np.uint32)) for n in range(4)]
cut = os.path.join(dxx, '_cut.fxs'); cut = cut if os.path.exists(cut) else None

def run(path, m, p, skip=0):
    fx = lib.tc_fx_load_file(path.encode('mbcs')); c = lib.tc_card_create(lib.tc_fx_generation(fx))
    for n in range(4): lib.tc_card_set_input(c, n, PICS[n].ctypes.data)
    if cut:
        cf = lib.tc_fx_load_file(cut.encode('mbcs'))
        for k in range(lib.tc_fx_fields(cf)): lib.tc_fx_play_field(cf, k, c, main, prev)
        lib.tc_fx_free(cf)
    frames = []
    for k in range(lib.tc_fx_select_fields(fx) + skip, lib.tc_fx_fields(fx)):
        if lib.tc_fx_play_field(fx, k, c, m, p) == 1:
            frames.append(np.frombuffer(bytes((ctypes.c_uint32 * (752 * 480)).from_address(lib.tc_card_program(c))), dtype=np.uint32).reshape(480, 752).copy())
    lib.tc_card_destroy(c); lib.tc_fx_free(fx)
    return frames

def rgb(x): return np.dstack([x & 255, (x >> 8) & 255, (x >> 16) & 255]).astype(np.uint8)
os.makedirs(out, exist_ok=True)
for f in names:
    a = run(os.path.join(d12, f), main, prev)
    best = None
    for skip in (0, 1):
        b = run(os.path.join(dxx, f), 0, 0, skip)
        for sh in range(-3, 4):
            idx = [(k, k + sh) for k in range(len(a)) if 0 <= k + sh < len(b)]
            same = sum(np.array_equal(a[i], b[j]) for i, j in idx)
            if best is None or same > best[0]: best = (same, skip, sh, idx, b)
    same, skip, sh, idx, b = best
    diffs = [(i, j, int((a[i] != b[j]).sum())) for i, j in idx if not np.array_equal(a[i], b[j])]
    print('%s: %d frames, %d same (field skip %d, frame shift %d)' % (f, len(idx), same, skip, sh))
    if diffs:
        print('   differing frames (pixels): ' + ' '.join('%d(%d)' % (i, n) for i, j, n in diffs[:40]))
        for i, j, n in sorted(diffs, key=lambda t: -t[2])[:2]:
            d = a[i] != b[j]; ys, xs = np.nonzero(d)
            print('   frame %d: rows %d..%d cols %d..%d' % (i, ys.min(), ys.max(), xs.min(), xs.max()))
            dm = np.zeros((480, 752, 3), dtype=np.uint8); dm[d] = (255, 255, 255)
            Image.fromarray(np.hstack([rgb(a[i]), rgb(b[j]), dm])).resize((1128, 240)).save(os.path.join(out, '%s-%d.png' % (os.path.splitext(f)[0], i)))
