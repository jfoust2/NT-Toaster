# SPDX-License-Identifier: GPL-3.0-or-later
"""Cross-check the C script player (tc_fx) against the Python one (player/fxs.py): same script, same
inputs, two cards -> identical Program/Preview CRCs every frame. Usage: fx_crosscheck.py SCRIPT.fxs ..."""
import sys, os, ctypes, glob
import numpy as np
sys.path.insert(0, r'C:\claude\toaster\NT-Toaster\player')
import fxs
from PIL import Image
lib = fxs.card_lib()
lib.tc_fx_load_file.restype = ctypes.c_void_p; lib.tc_fx_load_file.argtypes = [ctypes.c_char_p]
lib.tc_fx_free.argtypes = [ctypes.c_void_p]
lib.tc_fx_fields.argtypes = [ctypes.c_void_p]; lib.tc_fx_select_fields.argtypes = [ctypes.c_void_p]
lib.tc_fx_play_field.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
pics = []
for n in range(4):
    p = r'C:\claude\toaster\work\traces\in20\input%d.png' % (n + 1)
    if os.path.exists(p):
        a = np.asarray(Image.open(p).convert('RGB').resize((752, 480))).astype(np.uint32)
        pics.append((n, np.ascontiguousarray(a[:, :, 0] | (a[:, :, 1] << 8) | (a[:, :, 2] << 16) | 0xFF000000)))
total = bad = 0
for path in sys.argv[1:]:
    for f in sorted(glob.glob(path)):
        gen, meta, fields = fxs.load(f)
        fx = lib.tc_fx_load_file(f.encode())
        assert fx, f
        assert lib.tc_fx_fields(fx) == len(fields) and lib.tc_fx_select_fields(fx) == int(meta.get('select_fields', 0))
        for buses in (None, (2, 1), (3, 4)):
            ca, cb = lib.tc_card_create(gen), lib.tc_card_create(gen)
            for n, pic in pics:
                lib.tc_card_set_input(ca, n, pic.ctypes.data); lib.tc_card_set_input(cb, n, pic.ctypes.data)
            m = {}
            if buses: m = {int(meta['main']) - 1: buses[0] - 1, int(meta['prev']) - 1: buses[1] - 1}
            frames = diff = 0
            for k, lines in enumerate(fields):
                st = fxs.play_fields(ca, gen, [lines], m)
                done = lib.tc_fx_play_field(fx, k, cb, buses[0] if buses else 0, buses[1] if buses else 0)
                if done == 1:
                    frames += 1
                    same = fxs.crc_pic(lib.tc_card_program(ca)) == fxs.crc_pic(lib.tc_card_program(cb)) and fxs.crc_pic(lib.tc_card_preview(ca)) == fxs.crc_pic(lib.tc_card_preview(cb))
                    diff += not same
            total += frames; bad += diff
            print('%-34s buses %-9s %3d frames, %d differ' % (os.path.basename(f), buses or 'recorded', frames, diff))
            lib.tc_card_destroy(ca); lib.tc_card_destroy(cb)
        lib.tc_fx_free(fx)
print('TOTAL %d frames, %d differ' % (total, bad))
sys.exit(1 if bad else 0)
