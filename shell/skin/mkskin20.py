# SPDX-License-Identifier: GPL-3.0-or-later
"""Cut the Toaster 2.0 Switcher skin for the NT-Toaster shell out of native pictures of the emulated Switcher
(skin/shots/panel20-*.png from vtshots20.py) -> shell/skin20.dat, same 'NTS1' format as skin31.dat.

Pieces: `panel` (the whole 716x484 screen), cell_<P><r><k> (80x50 croutons of pages A-F), bus_1..4 / bus_BKG and
their _lit versions, tab_A..F (+_lit), take, auto, spd_S/M/F (+_lit), tbar_slot, tbar_handle, pal_*.
The 2.0 panel lights a button by turning its face dark and its letters white; the mapping is read off the
same button lit and unlit, as for 3.1."""
import os, struct, numpy as np
from PIL import Image
here = os.path.dirname(os.path.abspath(__file__)); shots = os.path.join(here, 'shots')
COL = dict(bg=(85, 85, 85), face=(170, 170, 170), black=(0, 0, 0), light=(255, 255, 255))

def load(name):
    # The Switcher screens are interlaced: two static fields a line apart. The emulator's "native" capture
    # weaves them onto the wrong rows of each pair (the lower field first), which breaks every fine stroke;
    # swapping the rows of each pair gives the picture the deinterlacer shows (see vtfields20.py).
    p = os.path.join(shots, 'panel20-%s.png' % name)
    if not os.path.exists(p): return None
    n = np.asarray(Image.open(p).convert('RGB')); w = n.copy(); w[0::2] = n[1::2]; w[1::2] = n[0::2]
    return w
pieces = {}
def add(name, arr): pieces[name] = np.ascontiguousarray(arr[:, :, :3]).astype(np.uint8)
def crop(im, x, y, w, h): return im[y:y + h, x:x + w]

base = load('base'); lit1 = load('lit1'); pageA = load('A')
# --- the lit mapping: the "1" button unlit (Overlay row) and lit (Program row) in the base picture
lit_map = {}
u, l = crop(base, 44, 273, 46, 32), crop(base, 44, 321, 46, 32)
for y in range(32):
    for x in range(46):
        a, b = tuple(u[y, x]), tuple(l[y, x])
        if a != b: lit_map.setdefault(a, {}); lit_map[a][b] = lit_map[a].get(b, 0) + 1
lit_map = {a: max(d, key=d.get) for a, d in lit_map.items()}
unlit_map = {b: a for a, b in lit_map.items()}
print('lit mapping:', lit_map)
# the mapping itself goes into the skin as a two-row picture: sources above, their lit colours below
add('litmap', np.array([list(lit_map.keys()), list(lit_map.values())], dtype=np.uint8))
def recolour(arr, m):
    out = arr.copy()
    for a, b in m.items():
        s = (arr[:, :, 0] == a[0]) & (arr[:, :, 1] == a[1]) & (arr[:, :, 2] == a[2]); out[s] = b
    return out
relit = lambda a: recolour(a, lit_map)
unlit = lambda a: recolour(a, unlit_map)

# --- croutons: 80x50 at (44 + 80k, 29 + 50r); page X's picture has X11 selected (lit), page A's has A12
for page in 'ABCDEF':
    im = load(page)
    if im is None: print('no picture for page', page); continue
    for r in range(4):
        for k in range(8):
            c = crop(im, 44 + 80 * k, 29 + 50 * r, 80, 50)
            if r == 0 and k == 0 and page != 'A': c = unlit(c)
            if page == 'A' and r == 0 and k == 1: c = crop(base, 44 + 80 * k, 29 + 50 * r, 80, 50)   # A12 unlit in the base picture
            add('cell_%s%d%d' % (page, r + 1, k + 1), c)

# --- bus buttons with their glyphs: the Overlay row of the base picture has all seven unlit
for k, nm in enumerate(['1', '2', '3', '4', 'DV1', 'DV2', 'BKG']):
    b = crop(base, 44 + 48 * k, 273, 46, 32); add('bus_' + nm, b); add('bus_%s_lit' % nm, relit(b))
# --- tabs: A unlit in page B's picture, the rest in the base
pageB = load('B')
for k, ch in enumerate('ABCDEF'):
    src = pageB if ch == 'A' and pageB is not None else base
    t = crop(src, 396 + 48 * k, 233, 46, 18); add('tab_' + ch, t); add('tab_%s_lit' % ch, relit(t))
# --- take, auto, speeds (S and F unlit in the base, M unlit where S is lit)
add('take', crop(base, 523, 358, 64, 30)); add('take_lit', relit(pieces['take']))
add('auto', crop(base, 523, 393, 64, 30)); add('auto_lit', relit(pieces['auto']))
for k, ch in enumerate('SMF'):
    src = lit1 if ch == 'M' and lit1 is not None else base
    b = crop(src, 588 + 32 * k, 393, 30, 30); add('spd_' + ch, b); add('spd_%s_lit' % ch, relit(b))
frz = crop(base, 588, 358, 96, 30)
if tuple(frz[4, 4]) == COL['bg']: frz = unlit(frz)                 # lit in the pictures: put it back unlit
add('freeze', frz)
# --- the T-bar: the slot with its caps (the handle sat over rows 316..336: plain slot there), the handle cylinder
slot = crop(base, 444, 308, 16, 120).copy(); slot[6:30] = slot[60]
add('tbar_slot', slot); add('tbar_handle', crop(base, 411, 316, 82, 20))
for k, v in COL.items(): add('pal_' + k, np.array([[v]], dtype=np.uint8))
# --- the whole screen as the panel's background (the shell overdraws everything that moves)
bg = base.copy(); bg[358:388, 588:684] = pieces['freeze']        # FREEZE unlit in the background too
add('panel', bg)

out = bytearray(b'NTS1' + struct.pack('<H', len(pieces)))
for name, arr in pieces.items():
    hh, ww = arr.shape[:2]
    out += name.encode('latin1')[:31].ljust(32, b'\0') + struct.pack('<HH', ww, hh) + arr.tobytes()
dst = os.path.join(here, '..', 'skin20.dat'); open(dst, 'wb').write(out)
print('skin20.dat: %d pieces, %d bytes' % (len(pieces), len(out)))

sheet = [(n, a) for n, a in pieces.items() if not n.startswith('cell_') and not n.startswith('pal_') and n != 'panel']
W = 3 * 420; y = 4; x = 4; rowh = 0
img = Image.new('RGB', (W, 1400), (60, 60, 60))
for n, a in sheet:
    hh, ww = a.shape[:2]
    if x + ww * 3 + 8 > W: x = 4; y += rowh + 6; rowh = 0
    img.paste(Image.fromarray(a).resize((ww * 3, hh * 3), Image.NEAREST), (x, y)); x += ww * 3 + 8; rowh = max(rowh, hh * 3)
img.crop((0, 0, W, y + rowh + 8)).save(os.path.join(here, 'skin20-sheet.png'))
