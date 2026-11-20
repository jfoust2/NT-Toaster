# SPDX-License-Identifier: GPL-3.0-or-later
"""The Toaster 2.0 Switcher's two faces for the keypad box under the tabs -> shell/switcher_font.h (panel.c draws the
name, the number and the clip level with them, in NT-Toaster and its web version):
  - the effect name: SysFonts/Switcher/12.16C, an Amiga ColorFont (12 high, four grey levels in its 16 colours);
  - the number: ten 16x12 digits inside Toaster/Switcher.main, two interleaved bitplanes, 56 bytes apart
    (found by matching the "011" of a captured Switcher screen; both reproduce that screen pixel for pixel).
Reads the Toaster 2.0 install (default: the working copy ../../../amiga/toaster-dhj).

    python mkfont20.py [TOASTER20_DIR]
"""
import os, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, '..', '..', '..', 'amiga', 'toaster-dhj')
DIGITS_AT, DIGIT_STRIDE = 42000, 56            # in Switcher.main (the 1992 2.0 build, 'Switcher.main_v2.0' has them too)

def colorfont(path):
    f = open(path, 'rb').read()
    assert struct.unpack('>I', f[:4])[0] == 0x3F3 and struct.unpack('>I', f[0x18:0x1C])[0] == 0x3E9
    d = f[0x20:]                                                     # the code hunk: pointers are offsets into it
    u16 = lambda o: struct.unpack('>H', d[o:o + 2])[0]; s16 = lambda o: struct.unpack('>h', d[o:o + 2])[0]
    u32 = lambda o: struct.unpack('>I', d[o:o + 4])[0]
    tf = 0x3A                                                        # after moveq/rts and the DiskFontHeader
    ys, base, lo, hi = u16(tf + 20), u16(tf + 26), d[tf + 32], d[tf + 33]
    mod, loc, spc, kern = u16(tf + 38), u32(tf + 40), u32(tf + 44), u32(tf + 48)
    ctf = tf + 52; depth = d[ctf + 2]; planes = [u32(ctf + 12 + 4 * i) for i in range(depth)]
    def level(x, y):
        v = 0
        for p, a in enumerate(planes): v |= (d[a + y * mod + x // 8] >> (7 - x % 8) & 1) << p
        assert v in (0, 5, 10, 15), v                                # greys only: 0, 1/3, 2/3, white
        return v // 5
    glyphs = []
    for c in range(lo, hi + 1):
        i = c - lo
        off, w = u16(loc + 4 * i), u16(loc + 4 * i + 2)
        rows = [''.join(str(level(off + x, y)) for x in range(w)) for y in range(ys)]
        glyphs.append((c, w, s16(spc + 2 * i), s16(kern + 2 * i), rows))
    return ys, base, glyphs

def digits(path):
    b = open(path, 'rb').read(); out = []
    for g in range(10):
        o = DIGITS_AT + g * DIGIT_STRIDE; rows = []
        for y in range(12):
            p0, p1 = struct.unpack('>HH', b[o + y * 4:o + y * 4 + 4])
            rows.append(''.join(str((p0 >> (15 - x) & 1) | (p1 >> (15 - x) & 1) << 1) for x in range(16)))
        out.append(rows)
    assert out[0][0] == '0000013333310000' and out[1][3] == '0000033330000000', 'Switcher.main: the digits are not where expected'
    return out

ys, base, glyphs = colorfont(os.path.join(SRC, 'SysFonts', 'Switcher', '12.16C'))
dg = digits(os.path.join(SRC, 'Toaster', 'Switcher.main'))
o = ['/* SPDX-License-Identifier: GPL-3.0-or-later */',
     '/* Made by shell/skin/mkfont20.py from the Toaster 2.0 install: the Switcher\'s keypad faces, grey levels 0..3 per pixel. */',
     '#define SWF_H %d' % ys, '#define SWF_LO %d' % glyphs[0][0], '#define SWF_HI %d' % glyphs[-1][0],
     'typedef struct { signed char width, space, kern; const char *rows[%d]; } swf_glyph;' % ys,
     'static const swf_glyph swf_name[] = {']
for c, w, sp, kn, rows in glyphs:
    o.append('    { %d, %d, %d, { %s } },   /* %s */' % (w, sp, kn, ', '.join('"%s"' % r for r in rows), repr(chr(c)).replace('*/', '* /')))
o += ['};', '/* the number: 16 x 12 */', 'static const char *swf_digit[10][12] = {']
for g, rows in enumerate(dg): o.append('    { %s },   /* %d */' % (', '.join('"%s"' % r for r in rows), g))
o.append('};')
dst = os.path.join(HERE, '..', 'switcher_font.h')
open(dst, 'w', newline='\n').write('\n'.join(o) + '\n')
print(dst, len(glyphs), 'glyphs + 10 digits')
