# SPDX-License-Identifier: GPL-3.0-or-later
"""Build grid31.dat for the NT-Toaster shell from the user's Toaster 3.1 install: the project file gives each
grid cell's effect file and label (288 cells, grids A..I), and the 80x48 button picture comes out of the
effect module the same way as on 2.0 (2 planes, word-interleaved; the offset is searched for when it is
not the usual one). The shipped grid31.dat was made this way; run it on your own install to rebuild it.

Usage: mkassets31.py [PROJECT] [EFFECTS_DIR] [--sheet OUT.png] [--shots DIR]
File: 'NTG2' u16 count | per cell: cell[4] label[24] file[24] u8 has_icon icon[11520] (80x48 RGB).
--shots DIR: for cells whose module gives no picture, crop it from DIR/grid31-<page>.png, a screenshot of
the emulated Switcher showing that grid (made by the capture tools)."""
import os, struct, sys
args = sys.argv[1:]
def opt(name, default=None):
    if name in args:
        i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v
    return default
sheet = opt('--sheet'); shots = opt('--shots')
project = args[0] if len(args) > 0 else r'C:\claude\toaster\amiga\toaster31\Project\000.PJ.System4000'
effects = args[1] if len(args) > 1 else r'C:\claude\toaster\amiga\toaster31\Toaster\EFFECTS'
GREY = [(0, 0, 0), (96, 96, 96), (170, 170, 170), (255, 255, 255)]

d = open(project, 'rb').read()
REC, FIRST = 112, 70
def cstr(b): return b.split(b'\0')[0].decode('latin1').strip()
files = {f.lower(): f for f in os.listdir(effects)}
cells = []
o = FIRST
for k in range(288):
    # a record: file name[32], u32 extra bytes (positionable effects carry 40), u32, u32, label[32], 36 bytes of settings
    name = cstr(d[o:o + 32]) if o + 76 <= len(d) else ''
    label = cstr(d[o + 44:o + 76]) if o + 76 <= len(d) else ''
    extra = int.from_bytes(d[o + 32:o + 36], 'big') if o + 36 <= len(d) else 0
    cells.append(dict(cell='%s%d%d' % ('ABCDEFGHI'[k // 32], 1 + (k % 32) // 8, 1 + k % 8), file=name, label=label))
    o += REC + (extra if extra < 4096 else 0)

def planes_at(data, off):
    px = bytearray(3840)
    for y in range(48):
        for wx in range(5):
            o = off + (y * 5 + wx) * 4
            p0 = int.from_bytes(data[o:o + 2], 'big'); p1 = int.from_bytes(data[o + 2:o + 4], 'big')
            for b in range(16):
                px[y * 80 + wx * 16 + b] = ((p0 >> (15 - b)) & 1) | (((p1 >> (15 - b)) & 1) << 1)
    return px

def looks_like_icon(px):
    """A button picture has a light bevel: top row and left column mostly white, bottom/right mostly dark."""
    top = sum(1 for x in range(2, 78) if px[x] == 3); left = sum(1 for y in range(2, 46) if px[y * 80] == 3)
    bottom = sum(1 for x in range(2, 78) if px[47 * 80 + x] in (0, 1)); right = sum(1 for y in range(2, 46) if px[y * 80 + 79] in (0, 1))
    return top > 60 and left > 34 and bottom > 60 and right > 34

def icon_of(path):
    data = open(path, 'rb').read()
    if len(data) >= 0x130 + 960:
        px = planes_at(data, 0x130)
        if looks_like_icon(px): return px, 0x130
    return None, None           # 3.1 modules keep their button picture in another form: use --shots

out = bytearray(b'NTG2' + struct.pack('<H', len(cells)))
got = 0; offs = {}; noicon = []
pages = {}
for c in cells:
    rgb = bytes(11520); has = 0
    fn = files.get(c['file'].lower())
    if fn:
        px, off = icon_of(os.path.join(effects, fn))
        if px is not None:
            rgb = b''.join(bytes(GREY[v]) for v in px); has = 1; got += 1; offs[off] = offs.get(off, 0) + 1
    if not has and shots and c['label']:
        p = os.path.join(shots, 'grid31-%s.png' % c['cell'][0])
        if os.path.exists(p):
            from PIL import Image
            im = pages.get(p) or Image.open(p).convert('RGB'); pages[p] = im
            row, col = int(c['cell'][1]) - 1, int(c['cell'][2]) - 1
            sx, sy = im.size[0] / 716.0, im.size[1] / 540.0
            x0, y0 = 16.5 + col * 85.57, 37 + row * 62.9
            rgb = im.crop((int(x0 * sx), int(y0 * sy), int((x0 + 80.5) * sx), int((y0 + 56) * sy))).resize((80, 48), Image.LANCZOS).tobytes(); has = 1
    if not has and c['label']: noicon.append('%s %s (%s)' % (c['cell'], c['label'], c['file']))
    c['rgb'] = rgb; c['has'] = has
    out += c['cell'].encode().ljust(4, b'\0') + c['label'].encode('latin1')[:23].ljust(24, b'\0') + c['file'].encode('latin1')[:23].ljust(24, b'\0') + bytes([has]) + rgb
dst = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'grid31.dat')
open(dst, 'wb').write(out)
named = sum(1 for c in cells if c['label'])
print('grid31.dat: %d cells, %d with an effect, %d pictures from the modules (offsets %s), %d bytes' % (len(cells), named, got, offs, len(out)))
if noicon: print('no picture: ' + '; '.join(noicon[:40]))
if sheet:
    from PIL import Image
    npages = (len(cells) + 31) // 32
    im = Image.new('RGB', (8 * 84 + 4, npages * (4 * 52 + 12)), (60, 60, 60))
    for k, c in enumerate(cells):
        if c['has']:
            pg, r, col = k // 32, (k % 32) // 8, k % 8
            im.paste(Image.frombytes('RGB', (80, 48), c['rgb']), (4 + col * 84, 6 + pg * (4 * 52 + 12) + r * 52))
    im.save(sheet)
