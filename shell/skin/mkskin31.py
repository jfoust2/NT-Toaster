# SPDX-License-Identifier: GPL-3.0-or-later
"""Build skin31.dat for the NT-Toaster shell from native pictures of the Toaster 3.1 Switcher panel
(shots/panel31-*.png from vtshots31.py, 716x484, eight colours). The shipped skin31.dat was made this way from pictures of the author's Switcher; run it on pictures of your own to rebuild it.

Pieces (all RGB, native pixels):
  cell_<CELL>        a crouton with its bevel, 78x50, every grid page that was photographed
  btn48, btn48_lit   a bus button face (48x32) without its digit;  tab, tab_lit (32x20) without its letter
  take, auto, S, M, F, freeze and *_lit as on the panel;  tbar_handle, tbar_bar, tbar_cap
  f_s_<ch>           the small capitals font (as in TAKE / VIDEO CONTROLS), one piece per character, common height
  f_b_<ch>           the big digits 1-4 of the bus buttons
  palette: bg, face, light, dark, dark2, black, lit, lit2 as 1x1 pieces
File: 'NTS1' u16 count | per piece: name[32] u16 w u16 h RGB[w*h]."""
import os, struct, sys
import numpy as np
from PIL import Image
here = os.path.dirname(os.path.abspath(__file__)); shots = os.path.join(here, 'shots')
COL = dict(bg=(98, 96, 96), face=(144, 146, 144), black=(0, 0, 0), light=(210, 210, 208), dark=(48, 48, 48), dark2=(80, 82, 80), lit2=(194, 178, 112), lit=(242, 224, 112))

def load(name):
    # interlaced screen, and the emulator's native capture weaves the two fields onto the wrong rows of each
    # pair: swap them back (see mkskin20.py / vtfields20.py)
    p = os.path.join(shots, 'panel31-%s.png' % name)
    if not os.path.exists(p): return None
    n = np.asarray(Image.open(p).convert('RGB')); w = n.copy(); w[0::2] = n[1::2]; w[1::2] = n[0::2]
    return w

# which picture shows which grid page (the ARexx page change takes effect after the picture named for it)
PAGES = {'A': 'S-3-4-B', 'B': 'F-2-1-C', 'C': 'DV1-DV2-D', 'D': 'frozen-4-3-E', 'E': 'key-F', 'F': 'G', 'G': 'H', 'H': 'I', 'I': 'page-I'}
pieces = {}
def add(name, arr): pieces[name] = np.ascontiguousarray(arr[:, :, :3]).astype(np.uint8)
def crop(im, x, y, w, h): return im[y:y + h, x:x + w]

# --- croutons, 78x50 at (61 + 80k, 44 + 50r)
for page, shot in PAGES.items():
    im = load(shot)
    if im is None: print('no picture for page', page); continue
    for r in range(4):
        for k in range(8):
            add('cell_%s%d%d' % (page, r + 1, k + 1), crop(im, 61 + 80 * k, 44 + 50 * r, 78, 50))

base = load('S-3-4-B'); alt = load('F-2-1-C'); dv = load('DV1-DV2-D'); frz = load('frozen-4-3-E'); keyf = load('key-F')
# the lit colour mapping: the same button lit (1 on Main in `base`) and unlit (in `alt`)
lit_map = {}
a, b = crop(alt, 60, 298, 48, 32), crop(base, 60, 298, 48, 32)
for y in range(32):
    for x in range(48):
        u, l = tuple(a[y, x]), tuple(b[y, x])
        if u != l: lit_map.setdefault(u, {}); lit_map[u][l] = lit_map[u].get(l, 0) + 1
lit_map = {u: max(d, key=d.get) for u, d in lit_map.items()}
print('lit mapping:', lit_map)
# the mapping itself goes into the skin as a two-row picture: sources above, their lit colours below
add('litmap', np.array([list(lit_map.keys()), list(lit_map.values())], dtype=np.uint8))
def relit(arr):
    out = arr.copy()
    for u, l in lit_map.items():
        m = (arr[:, :, 0] == u[0]) & (arr[:, :, 1] == u[1]) & (arr[:, :, 2] == u[2]); out[m] = l
    return out

# --- buttons: faces without their glyphs come from erasing ink to the face colour
def blank_face(arr):
    out = arr.copy()
    ink = (arr.sum(axis=2) < 250)                        # black and the dark greys (the shadow too)
    inner = np.zeros(ink.shape, bool); inner[3:-4, 3:-4] = True   # keep the bevel
    out[ink & inner] = COL['face']
    return out
btn = crop(alt, 60 + 48 * 3, 298, 48, 32)               # the "4" button, unlit
add('btn48', blank_face(btn)); add('btn48_lit', relit(blank_face(btn)))
# the bus buttons whole, with their digits: 1 unlit on the Preview row of `base`, 2-4 unlit on its Main row
for k in range(4):
    b = crop(base, 60 + 48 * k, 360 if k == 0 else 298, 48, 32); add('bus_%d' % (k + 1), b); add('bus_%d_lit' % (k + 1), relit(b))
add('tab', blank_face(crop(alt, 237 + 32 * 8, 246, 32, 20))); add('tab_lit', relit(pieces['tab']))
add('take', crop(base, 156, 414, 63, 22)); add('take_lit', relit(pieces['take']))
add('auto', crop(base, 240, 414, 62, 22)); add('auto_lit', relit(pieces['auto']))
add('spd', blank_face(crop(base, 302, 414, 32, 22))); add('spd_lit', relit(pieces['spd']))
# FREEZE is lit in every picture taken (the state toggles stuck): the unlit face comes from the lit one by the inverse mapping
unlit_map = {l: u for u, l in lit_map.items()}
def unlit(arr):
    out = arr.copy()
    for l, u in unlit_map.items():
        m = (arr[:, :, 0] == l[0]) & (arr[:, :, 1] == l[1]) & (arr[:, :, 2] == l[2]); out[m] = u
    return out
frz_lit = crop(base, 60, 414, 80, 22)
add('freeze', unlit(frz_lit) if tuple(crop(alt, 60, 414, 80, 22)[6, 8]) != COL['face'] else crop(alt, 60, 414, 80, 22)); add('freeze_lit', frz_lit)
# the T-bar: the slot runs the whole way (its caps show above and below the handle); the handle is the cylinder with its clamp
slot = crop(base, 450, 286, 16, 120).copy(); slot[7:33] = slot[50]                # the handle sat over these rows: plain slot there
add('tbar_slot', slot); add('tbar_handle', crop(base, 418, 292, 82, 24))
# the speed buttons with their own letters, unlit (from whichever picture shows them unlit) and lit
shots_all = [im for im in (base, alt, dv, frz, keyf, load('page-I'), load('base')) if im is not None]
for k, ch in enumerate('SMF'):
    x = 302 + 32 * k
    for im in shots_all:
        if tuple(im[420, x + 6]) == COL['face']: add('spd_%s' % ch, crop(im, x, 414, 32, 22)); add('spd_%s_lit' % ch, relit(pieces['spd_%s' % ch])); break
    else: print('no unlit picture of speed', ch)
# the whole screen as the panel's background: the picture with the pointer driven off the screen, with the few
# controls that picture shows lit put back unlit (the shell overdraws everything that moves)
# A11 is the selected crouton in every picture (the Switcher always has one selected): put it back unlit
pieces['cell_A11'] = unlit(pieces['cell_A11'])
bg = load('base')
if bg is not None:
    bg = bg.copy()
    bg[44:94, 61:139] = pieces['cell_A11']                           # A11 unlit
    bg[360:392, 300:348] = crop(base, 300, 360, 48, 32)            # DV2 on Preview
    bg[414:436, 60:140] = pieces['freeze']                          # FREEZE
    add('panel', bg)
else: print('no base picture: the shell will draw the panel frame itself')
for k, v in COL.items(): add('pal_' + k, np.array([[v]], dtype=np.uint8))

# --- the fonts: glyphs segmented from known words (columns with no ink separate the letters)
INK = [0]
def ink_mask(arr):
    """The letters are pure black (or, for the dimmed MAIN / PREVIEW labels, the dark grey); their shadow is not
    ink, nor are button outlines (rows or columns that are nearly all ink, which a loose box may include)."""
    ink = arr.sum(axis=2) == INK[0]
    if ink.size:
        rows = ink.mean(axis=1) > 0.97; cols = ink.mean(axis=0) > 0.97
        ink[rows, :] = False; ink[:, cols] = False
    return ink
def segment(arr, text, name, min_gap=1):
    """Cut `arr` (one word, tight rows) into len(text) glyphs by empty columns; returns None on a mismatch."""
    ink = ink_mask(arr); cols = ink.any(axis=0)
    runs = []; x = 0; W = len(cols)
    while x < W:
        while x < W and not cols[x]: x += 1
        if x >= W: break
        s = x
        while x < W and (cols[x] or (x + min_gap <= W and cols[x:x + min_gap].any() and False)): x += 1
        runs.append((s, x))
    letters = [c for c in text if c != ' ']
    if len(runs) != len(letters):
        print('  %s: %d glyph runs for %d letters in %r: widths %s' % (name, len(runs), len(letters), text, [e - s for s, e in runs])); return False
    for (s, e), ch in zip(runs, letters):
        if 'f_%s_%s' % (name, ch) not in pieces: add('f_%s_%s' % (name, ch), arr[:, s:min(e + 1, arr.shape[1])])   # with the shadow column
    return True
# small font words: (picture, x0, y0, x1, y1, text)
SMALL = [
    (base, 66, 31, 170, 44, 'EFFECTS'), (base, 66, 274, 250, 287, 'VIDEO CONTROLS'), (base, 150, 329, 232, 342, 'MAIN'),
    (base, 140, 391, 250, 404, 'PREVIEW'), (base, 540, 274, 640, 287, 'GRAPHICS'), (base, 536, 370, 660, 383, 'SUPERIMPOSE'),
    (keyf, 64, 418, 136, 431, 'FREEZE'), (base, 160, 418, 216, 431, 'TAKE'), (base, 244, 418, 300, 431, 'AUTO'),
    (base, 64, 250, 140, 263, 'SETUP'), (base, 540, 296, 590, 309, 'PAINT'), (base, 608, 296, 640, 309, 'CG'),
    (base, 560, 340, 700, 362, 'LOAD'), (alt, 256, 300, 300, 328, 'DV1'),
]
# find the tight ink rows of a font from its longest word, so all glyphs share one height
def tight_rows(samples):
    ys = []
    for im, x0, y0, x1, y1, text in samples:
        ink = ink_mask(im[y0:y1, x0:x1]); rows = np.nonzero(ink.any(axis=1))[0]
        ys.append((y0 + rows[0], y0 + rows[-1] + 1) if len(rows) else None)
    return ys
rows = tight_rows(SMALL)
h = max(b - a for r in rows if r for a, b in [r]); print('small font: glyph height %d' % h)
for (im, x0, y0, x1, y1, text), r in zip(SMALL, rows):
    if r is None: print('  no ink for', text); continue
    ra, rb = r
    top = rb - h                                         # align on the baseline
    word = im[top:rb + 1, x0:x1]                         # one more row for the shadow
    cols = ink_mask(word).any(axis=0); xs = np.nonzero(cols)[0]
    if not len(xs): print('  no ink for', text); continue
    segment(word[:, xs[0]:xs[-1] + 1], text, 's')
# the big digits: each is centred on its 48x32 button; take the whole glyph area with its shadow
for k in range(4):
    im = alt if k == 0 else base
    a = crop(im, 60 + 48 * k + 3, 302, 42, 25); ink = a.sum(axis=2) < 250
    ys = np.nonzero(ink.any(axis=1))[0]; xs = np.nonzero(ink.any(axis=0))[0]
    add('f_b_%d' % (k + 1), a[ys[0]:ys[-1] + 1, xs[0]:xs[-1] + 1])
# the dimmed labels MAIN / PREVIEW are drawn in the dark grey: segment them with that as ink
INK[0] = 48 * 3
for im, x0, y0, x1, y1, text in [(base, 150, 329, 232, 342, 'MAIN'), (base, 140, 391, 250, 404, 'PREVIEW')]:
    ink = ink_mask(im[y0:y1, x0:x1]); rws = np.nonzero(ink.any(axis=1))[0]
    if not len(rws): print('  no ink for', text); continue
    rb = y0 + rws[-1] + 1; word = im[rb - h:rb + 1, x0:x1]
    cols = ink_mask(word).any(axis=0); xs = np.nonzero(cols)[0]
    # recolour to the black-on-face look of the other glyphs
    w2 = word[:, xs[0]:xs[-1] + 1].copy(); m = w2.sum(axis=2) == 48 * 3; w2[m] = 0; w2[~m] = COL['face']
    INK[0] = 0; segment(w2, text, 's'); INK[0] = 48 * 3
INK[0] = 0
if 'f_s_B' not in pieces and 'f_s_P' in pieces:                           # no B anywhere on the panel: P's bowl twice
    P = pieces['f_s_P']; hh = P.shape[0]; body = hh - 1                     # the last row is the shadow
    B = P.copy(); top = (body + 1) // 2
    B[body - top:body] = P[:top][::-1]                                        # the top bowl mirrored for the bottom
    B[body - 1] = P[body - 1]                                                 # keep the stem's foot row
    ink = B.sum(axis=2) == 0; B[B.sum(axis=2) < 250] = COL['face']; B[ink] = 0
    sh = np.zeros_like(ink); sh[1:, 1:] = ink[:-1, :-1]; B[sh & ~ink] = COL['dark']
    add('f_s_B', B)
# the grid tabs with their own (smaller) letters, unlit; the shell recolours them when lit
pageI = load('page-I')                                                     # the pointer is off the tab row in this one
for k, ch in enumerate('ABCDEFGHI'):
    src = base if ch == 'I' or pageI is None else pageI
    add('tab_%s' % ch, crop(src, 237 + 32 * k, 246, 32, 20))
if 'f_s_W' not in pieces and 'f_s_V' in pieces:                           # no M or W on the panel: W = two V's, M = W upside down
    V = pieces['f_s_V']; hh, vw = V.shape[:2]; ov = 3
    W = np.full((hh, 2 * vw - ov, 3), COL['face'], np.uint8)
    for x0 in (0, vw - ov):
        sub = W[:, x0:x0 + vw]; ink = V.sum(axis=2) < 250; sub[ink] = V[ink]
    add('f_s_W', W)
    M = W[::-1].copy()                                                    # the shadow now sits above: redraw it below
    ink = M.sum(axis=2) == 0; M[M.sum(axis=2) < 250] = COL['face']; M[ink] = 0
    sh = np.zeros_like(ink); sh[1:, 1:] = ink[:-1, :-1]; M[sh & ~ink] = COL['dark']
    add('f_s_M', M)
have = sorted(k[4:] for k in pieces if k.startswith('f_s_'))
print('small font glyphs:', ''.join(have))

# --- write
out = bytearray(b'NTS1' + struct.pack('<H', len(pieces)))
for name, arr in pieces.items():
    hh, ww = arr.shape[:2]
    out += name.encode('latin1')[:31].ljust(32, b'\0') + struct.pack('<HH', ww, hh) + arr.tobytes()
dst = os.path.join(here, '..', 'skin31.dat'); open(dst, 'wb').write(out)
print('skin31.dat: %d pieces, %d bytes' % (len(pieces), len(out)))

# a contact sheet of the non-crouton pieces, 3x, for checking
sheet = [(n, a) for n, a in pieces.items() if not n.startswith('cell_') and not n.startswith('pal_')]
W = 3 * 420; y = 4; x = 4; rowh = 0; rowsout = []
img = Image.new('RGB', (W, 1400), (60, 60, 60))
for n, a in sheet:
    hh, ww = a.shape[:2]
    if x + ww * 3 + 8 > W: x = 4; y += rowh + 6; rowh = 0
    img.paste(Image.fromarray(a).resize((ww * 3, hh * 3), Image.NEAREST), (x, y)); x += ww * 3 + 8; rowh = max(rowh, hh * 3)
img.crop((0, 0, W, y + rowh + 8)).save(os.path.join(here, 'skin-sheet.png'))
