# SPDX-License-Identifier: GPL-3.0-or-later
"""NT-Toaster effect player, prototype 1: Toaster 2.0 AFX wipes on the original card.

Generates the Amiga fields the Switcher 2.0 sends for an AFX effect (as learnt from the
Forty trace, 2026-11-09) and feeds them to libtoastercard; optionally compares every line's
card codes and every frame's Program/Preview CRC with a Copperline trace of the real thing.

Usage: fxplay.py EFFECT [--trace T.gz --t0 FIELD] [--inputs DIR] [--speed S|M|F] [--out DIR]

Field program (SLOW, one AFX frame per field), t0 = the field of the first header burst:
  t0        burst 1 (EH0 EH4[CDS=Dibgr] EH2 EH1 EH6 EH0), address headers, frame 0
  t0+1,+2   wipe headers (F000/7000/0000/0000), frame 0
  t0+3+j    frame 1+j, j = 0..N-2                      (frame k at t0+2+k)
  t0+2+N    burst 2 (same, EH4 CDS=Cd), address headers, frame N-1
  then      frame N-1 with the marker write lines at vpos 20 (+262 on odd fields), 8 fields
  t0+11+N   burst 3 (buses swapped: AM=Vid1, PV=Vid0), address headers, blank
Forty: N = 60 frames -> frames 1..59 at 7250..7308, burst 2 at 7307?  (see notes; the trace
shows burst 2 at t0+60 with frame 58 and the solid tail from t0+61.)
"""
import sys, os, gzip, struct, ctypes, zlib
import numpy as np
sys.path.insert(0, r'C:\claude\toaster\tools\effects')
import afx

LP, LINES_PER_FIELD = 768, 285          # card pixels per line; lines vpos 20..304
VPOS0, PIC0, PIC_ROWS = 20, 21, 241     # first traced line; first picture line; picture rows
BITMAP_X0 = 12                          # card pixel of bitmap column 0
HDR_X0, HDR_BITS = 4, 8                 # sprite header: pixel pairs from px 4, bits 15..8 visible

def colour_of_code(v):
    """Canonical Amiga colour (as RGBA u32, R in the low byte) carrying card code v on the 1990 card."""
    r = 0x88 if v & 1 else 0x77
    g = 0x88 if v & 2 else 0x77
    b = 0x66 + (0x22 if v & 4 else 0) + (0x11 if v & 8 else 0)
    return 0xFF000000 | (b << 16) | (g << 8) | r

def colour_of_12bit(c):
    r, g, b = (c >> 8) & 0xF, (c >> 4) & 0xF, c & 0xF
    return 0xFF000000 | ((b * 0x11) << 16) | ((g * 0x11) << 8) | (r * 0x11)

BG = colour_of_code(0)

def bursts(am, bm, pv):
    """The three six-line header bursts of a wipe from Program mux `am` to Preview mux `bm`/`pv`
    (values as the Switcher 2.0 sends them; the B word's high nibble is the line's index 0..5)."""
    eh0a = (0x8F00, 0x7400, 0x0000, 0x0F00)
    eh0b = (0x8F00, 0x7500, 0x5100, 0x0F00)
    eh6 = (0xB000, 0xF800, 0x4800, 0x0F00)
    def eh4(cds): return (0x9F00, 0xFF00, 0x1000 | (cds << 8), 0x0F00)
    def eh2(a, b): return (0xA000 | (a << 8), 0xF000, 0x2000 | (b << 8), 0x0F00)
    def eh1(p): return (0x4C00, 0xF000 | (p << 8), 0x3800, 0x0F00)
    b1 = [eh0a, eh4(4), eh2(am, bm), eh1(pv), eh6, eh0b]       # start: CDS = Dibgr
    b2 = [eh0a, eh4(7), eh2(am, bm), eh1(pv), eh6, eh0b]       # end of frames: CDS = Cd
    b3 = [eh0a, eh4(7), eh2(bm, bm), eh1(am), eh6, eh0b]       # buses swapped
    return b1, b2, b3

PIC_HDR = (0xF000, 0x7000, 0x0000, 0x0000)
MARK_HDR = (0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF)

class Effect:
    def __init__(self, path):
        self.h, frames = afx.parse(path)
        self.w, self.hh, self.depth = self.h['width'], self.h['height'], self.h['depth']
        rb, pb = self.w // 8, self.h['plane_bytes']
        pal = [colour_of_12bit(c) for c in self.h['palette']]
        while len(pal) < (1 << self.depth): pal.append(BG)
        self.pal = np.array(pal, dtype=np.uint32)
        self.frames = []
        for pic in frames:
            idx = np.zeros((self.hh, self.w), dtype=np.uint8)
            for p in range(self.depth):
                plane = np.frombuffer(pic[p * pb:(p + 1) * pb], dtype=np.uint8).reshape(self.hh, rb)
                idx |= (np.unpackbits(plane, axis=1)[:, :self.w] << p).astype(np.uint8)
            self.frames.append(idx)
        self.n = len(self.frames)
        # hires (736) maps 1:1 to card pixels; lores (384) and superhires (1472) scale by 2 / 0.5
        self.xscale = {736: 1, 384: 2, 1472: 0.5}.get(self.w, 1)

    def row_colours(self, frame, y):
        """Card pixels 12.. of bitmap row y of frame `frame` (RGBA u32), width 736."""
        idx = self.frames[frame][y]
        if self.xscale == 2: idx = np.repeat(idx, 2)
        elif self.xscale == 0.5: idx = idx[::2]
        return self.pal[idx[:736]]

    def left_border(self, frame, y):
        """Card pixels 0..3 of picture row y: bitmap columns -12..-9 in card pixels, which the display
        fetches from the memory just before the row, i.e. the end of row y-1 (None for row 0)."""
        if y <= 0: return None
        prev = self.frames[frame][y - 1]
        if self.xscale == 2:      # lores: card px -12..-9 = lores -6..-5
            cols = [self.w - 6, self.w - 6, self.w - 5, self.w - 5]
        elif self.xscale == 0.5:  # superhires: card px -12..-9 = shres -24,-22,-20,-18
            cols = [self.w - 24, self.w - 22, self.w - 20, self.w - 18]
        else:
            cols = [self.w - 12 + k for k in range(4)]
        return self.pal[prev[cols]]

def address_hdr(row):
    return (0xF000, 0x7000, (row & 15) << 12, (row >> 4) << 12)   # (row 240 reads 239 in some traces)

def make_line(hdr, bitmap_row, prev_row=None, fill=None):
    """One card line: 768 RGBA pixels. bitmap_row: 736 colours for px 12..747 or None (background);
    prev_row: the previous bitmap row (the display fetch starts 12 pixels before bitmap column 0, so
    px 0..3 show that row's pixels 724..727 from memory; px 4..11 are under the sprite); fill: the
    colour-0 register (background inside the display window)."""
    px = np.full(LP, fill if fill is not None else BG, dtype=np.uint32)
    if bitmap_row is not None:
        px[BITMAP_X0:BITMAP_X0 + 736] = bitmap_row
    if prev_row is not None:
        px[0:4] = prev_row[:4]           # the four border pixels (Effect.left_border)
    r, g, b, i = hdr
    for k in range(16):
        bit = 15 - k
        v = ((r >> bit) & 1) | (((g >> bit) & 1) << 1) | (((b >> bit) & 1) << 2) | (((i >> bit) & 1) << 3)
        if v and bit >= 8:          # the sprite's visible pixels (bits 15..8); bits 7..0 are the bitmap
            x = HDR_X0 + 2 * k
            px[x:x + 2] = colour_of_code(v)
    return px

def field_lines(kind, eff, frame, odd, muxes=(0, 1, 1)):
    """List of (vpos, hdr, pixels) for one field. kind: 'burst1'|'burst2'|'burst3'|'wipe'|'tail'."""
    out = []
    mark = kind == 'tail'
    fill = eff.pal[len(eff.h['palette']) - 1] if kind in ('burst2', 'tail') else None   # colour 0 = last palette entry after the wipe
    for vpos in range(VPOS0, VPOS0 + LINES_PER_FIELD):
        row = vpos - PIC0
        if 0 <= row < PIC_ROWS:
            bitmap = eff.row_colours(frame, row) if (frame is not None and row < eff.hh) else None
            prev = eff.left_border(frame, row) if (frame is not None and 0 < row <= eff.hh) else None
            if kind.startswith('burst') and row < 6:
                b1, b2, b3 = bursts(*muxes)
                hdr = {'burst1': b1, 'burst2': b2, 'burst3': b3}[kind][row]
            elif kind.startswith('burst'):
                hdr = address_hdr(row)
            else:
                hdr = PIC_HDR
            out.append((vpos, hdr, make_line(hdr, bitmap, prev, fill)))
        elif (mark or kind == 'burst2') and (vpos == 20 or (vpos == 262 and odd)):
            out.append((vpos, MARK_HDR, make_line(MARK_HDR, None, None, fill)))   # the marker write line: all fill colour
        else:
            out.append((vpos, (0, 0, 0, 0), np.full(LP, BG, dtype=np.uint32)))
    return out

def schedule(eff, speed='F'):
    """Yield (field_offset, kind, frame) for the whole transition.
    speed S/M/F = 3/2/1 fields per frame (STAT SPED -1/0/1; GRID resets to the effect's default, F for Forty).
    Frame k shows at t0+2+h*k for k = 1..n-3; the second burst takes frame n-2's slot; 8 tail fields; burst 3."""
    n = eff.n
    h = {'S': 3, 'M': 2, 'F': 1, 'slow': 3, 'medium': 2, 'fast': 1}[speed]
    yield 0, 'burst1', 0
    for j in range(1, 2 + h):                # frame 0 holds until frame 1 at t0+2+h
        yield j, 'wipe', 0
    for k in range(1, n - 2):
        for j in range(h):
            yield 2 + h * k + j, 'wipe', k
    b2 = 2 + h * (n - 2)
    yield b2, 'burst2', None                 # bitmap cleared, colour 0 = fill colour
    for j in range(1, 9):
        yield b2 + j, 'tail', None           # cleared bitmap, fill colour, marker write lines
    yield b2 + 9, 'burst3', None             # buses swapped; the panel returns (not the effect's business)

# ---------------------------------------------------------------- card + oracle
def lines_of(px):
    r, g, b = px & 255, (px >> 8) & 255, (px >> 16) & 255
    return (((r >> 3) & 1) | (((g >> 3) & 1) << 1) | (((b >> 3) & 1) << 2) | ((b & 1) << 3)).astype(np.uint8)

def load_trace(path, f0, f1):
    raw = open(path, 'rb').read()
    if raw[:2] == b'\x1f\x8b': raw = gzip.decompress(raw)
    L = {}; O = {}; I = {}
    pos = 9
    while pos < len(raw):
        tag = raw[pos:pos+1]; pos += 1
        if tag == b'L':
            field, vpos, r, g, b, i, n = struct.unpack_from('<IHHHHHH', raw, pos); pos += 16
            if f0 <= field <= f1:
                L.setdefault(field, {})[vpos] = ((r, g, b, i), lines_of(np.frombuffer(raw[pos:pos+n*4], dtype=np.uint32)))
            pos += n*4
            if field > f1: break
        elif tag == b'E': pos += 13
        elif tag == b'I':
            field, nn, cnt = struct.unpack_from('<IBI', raw, pos); pos += 9
            if nn not in I: I[nn] = np.frombuffer(raw[pos:pos+cnt*4], dtype=np.uint32).copy()
            pos += cnt*4
        elif tag == b'O':
            vals = struct.unpack_from('<I6I', raw, pos); pos += 28
            O[vals[0]] = vals[1:]
    return L, O, I

def main():
    args = sys.argv[1:]
    def opt(name, default=None, conv=str):
        if name in args:
            i = args.index(name); v = conv(args[i + 1]); del args[i:i + 2]; return v
        return default
    trace = opt('--trace'); t0 = opt('--t0', 0, int); indir = opt('--inputs'); out = opt('--out'); speed = opt('--speed', 'F')
    muxes = tuple(int(x) for x in opt('--muxes', '0,1,1').split(','))   # AM, BM, PV at the start
    eff = Effect(args[0])
    print('effect %s: %dx%d depth %d, %d frames, palette %s' % (os.path.basename(args[0]), eff.w, eff.hh, eff.depth, eff.n, ['%03x' % c for c in eff.h['palette']]))
    plan = list(schedule(eff, speed))
    lib = ctypes.CDLL(r'C:\claude\toaster\NT-Toaster\libtoastercard\build\toastercard.dll')
    class HEADER(ctypes.Structure):
        _fields_ = [('r', ctypes.c_uint16), ('g', ctypes.c_uint16), ('b', ctypes.c_uint16), ('i', ctypes.c_uint16)]
    lib.tc_card_create.restype = ctypes.c_void_p; lib.tc_card_create.argtypes = [ctypes.c_int]
    lib.tc_card_set_input.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p]
    lib.tc_card_line.argtypes = [ctypes.c_void_p, ctypes.c_int, HEADER, ctypes.c_void_p]
    lib.tc_card_end_field.argtypes = [ctypes.c_void_p]; lib.tc_card_end_field.restype = ctypes.c_int
    lib.tc_card_program.argtypes = [ctypes.c_void_p]; lib.tc_card_program.restype = ctypes.c_void_p
    lib.tc_card_preview.argtypes = [ctypes.c_void_p]; lib.tc_card_preview.restype = ctypes.c_void_p
    card = lib.tc_card_create(0)
    L = O = None; keep = []
    if trace:
        L, O, I = load_trace(trace, t0, t0 + plan[-1][0] + 2)
        for n, pic in I.items(): keep.append(pic); lib.tc_card_set_input(card, n & 3, pic.ctypes.data)
        print('trace: %d fields, %d output records, inputs %s' % (len(L), len(O), sorted(I)))
    if indir:
        from PIL import Image
        for n in range(4):
            p = os.path.join(indir, 'input%d.png' % (n + 1))
            if os.path.exists(p):
                a = np.asarray(Image.open(p).convert('RGB').resize((752, 480))).astype(np.uint32)
                pic = np.ascontiguousarray(a[:, :, 0] | (a[:, :, 1] << 8) | (a[:, :, 2] << 16) | 0xFF000000)
                keep.append(pic); lib.tc_card_set_input(card, n, pic.ctypes.data)
    def crc_pic(ptr):
        return zlib.crc32(bytes((ctypes.c_uint32 * (752 * 480)).from_address(ptr))) & 0xFFFFFFFF
    # the card composes a frame every second field; align its phase with the trace's output records
    if O:
        first_o = min(O)
        if (t0 - first_o) % 2 == 0:       # our frames complete at t0+1, t0+3, ...
            for vpos in range(VPOS0, VPOS0 + LINES_PER_FIELD):
                blank = np.full(LP, BG, dtype=np.uint32); lib.tc_card_line(card, vpos, HEADER(0, 0, 0, 0), blank.ctypes.data)
            lib.tc_card_end_field(card)
    stats = dict(fields=0, lines_exact=0, lines_total=0, hdr_exact=0, frames=0, prog_ok=0, prev_ok=0)
    for off, kind, frame in plan:
        field = t0 + off
        lines = field_lines(kind, eff, frame, odd=(field & 1) == 1, muxes=muxes)
        for vpos, hdr, px in lines:
            if L and field in L and vpos in L[field] and (kind != 'burst3' or vpos < 27):
                thdr, tcodes = L[field][vpos]
                codes = lines_of(px)
                stats['lines_total'] += 1
                if np.array_equal(codes, tcodes): stats['lines_exact'] += 1
                if (thdr[0] & 0xFF00, thdr[1] & 0xFF00, thdr[2] & 0xFF00, thdr[3] & 0xFF00) == tuple(h & 0xFF00 for h in hdr): stats['hdr_exact'] += 1
                elif off < 3 or kind != 'wipe' or vpos in (21, 100, 261):
                    pass
            buf = np.ascontiguousarray(px)
            lib.tc_card_line(card, vpos, HEADER(*hdr), buf.ctypes.data)
        done = lib.tc_card_end_field(card); stats['fields'] += 1
        if done and O and field in O:
            stats['frames'] += 1
            gp, gv = crc_pic(lib.tc_card_program(card)), crc_pic(lib.tc_card_preview(card))
            okp, okv = gp == O[field][0], gv == O[field][1]
            stats['prog_ok'] += okp; stats['prev_ok'] += okv
            if not (okp and okv) or off < 6:
                print('field %d (%s frame %s): Program %s Preview %s' % (field, kind, frame, 'ok' if okp else 'BAD %08X/%08X' % (gp, O[field][0]), 'ok' if okv else 'BAD %08X/%08X' % (gv, O[field][1])))
        if L and field in L and kind != 'burst3':
            bad = [(vpos) for vpos, hdr, px in lines if vpos in L[field] and not np.array_equal(lines_of(px), L[field][vpos][1])]
            if bad and (len(bad) > 3 or off < 4 or kind != 'wipe'):
                v = bad[0]; thdr, tcodes = L[field][v]; mine = [l for l in lines if l[0] == v][0]
                diff = np.nonzero(lines_of(mine[2]) != tcodes)[0]
                print('  field %d %s: %d lines differ, e.g. vpos %d hdr mine %04X/%04X/%04X/%04X trace %04X/%04X/%04X/%04X, first diff px %s mine %s trace %s' % (
                    field, kind, len(bad), v, *mine[1], *thdr, diff[:6].tolist(), lines_of(mine[2])[diff[:6]].tolist(), tcodes[diff[:6]].tolist()))
        if out:
            from PIL import Image
            os.makedirs(out, exist_ok=True)
            if done:
                a = np.frombuffer(bytes((ctypes.c_uint32 * (752*480)).from_address(lib.tc_card_program(card))), dtype=np.uint32).reshape(480, 752)
                Image.fromarray(np.dstack([a & 255, (a >> 8) & 255, (a >> 16) & 255]).astype(np.uint8)).save(os.path.join(out, 'p%04d.png' % field))
    print(stats)

if __name__ == '__main__':
    main()
