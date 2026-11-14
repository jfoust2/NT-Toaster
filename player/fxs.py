# SPDX-License-Identifier: GPL-3.0-or-later
"""Effect field scripts (FXS): the control fields a Toaster effect sends to the card, recorded from a
Copperline trace of the real Switcher and played back into libtoastercard.

A script holds, per field, every line's header words and its 768 card codes (4-bit, run-length
coded). Pixels are regenerated from the codes with canonical colours, so the card sees exactly what
it saw in the emulator. The video-input muxes in the header bursts are rewritten at playback for the
buses in use (recorded Main/Preview inputs -> current).

File: 'FXS2' | u8 gen (0 original, 1 4000) | u16 nfields | u16 metalen | meta JSON (name, cell, speed,
      main, prev = the Main/Preview inputs 1..4 when recorded, source, t0) |
      zlib( per field: u16 nlines, per line: u16 vpos, 4 x u16 hdr, u16 nruns, nruns x (u16 count, u8 code) )

Usage:
  fxs.py record TRACE.gz T0 T1 OUT.fxs [--gen original|4000]
  fxs.py play SCRIPT.fxs [--trace TRACE.gz --t0 FIELD] [--inputs DIR] [--buses MAIN,PREV] [--out DIR]
  fxs.py info SCRIPT.fxs
"""
import sys, os, gzip, json, struct, zlib, ctypes
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fxplay

RUN_DT = np.dtype([('n', '<u2'), ('v', 'u1')])
ELH_TOP = {8: 0, 4: 1, 0xA: 2, 6: 3, 9: 4, 5: 5, 0xB: 6, 7: 7}

def lines_of(px, gen):
    r, g, b = px & 255, (px >> 8) & 255, (px >> 16) & 255
    if gen == 0:
        return (((r >> 3) & 1) | (((g >> 3) & 1) << 1) | (((b >> 3) & 1) << 2) | ((b & 1) << 3)).astype(np.uint8)
    return (((r >> 1) & 1) | (((g >> 1) & 1) << 1) | ((b & 1) << 2) | (((b >> 1) & 1) << 3)).astype(np.uint8)

def colours_for(gen):
    """Canonical RGBA colour for each 4-bit code: original card $776-style; 4000 card low AGA bits."""
    out = np.zeros(16, dtype=np.uint32)
    for v in range(16):
        if gen == 0:
            out[v] = fxplay.colour_of_code(v)
        else:
            r = 0x60 | (0x02 if v & 1 else 0); g = 0x60 | (0x02 if v & 2 else 0)
            b = 0x60 | (0x01 if v & 4 else 0) | (0x02 if v & 8 else 0)
            out[v] = 0xFF000000 | (b << 16) | (g << 8) | r
    return out

def rle_bytes(codes):
    """Run-length code a line of 4-bit codes -> (run count, packed (u16 count, u8 code) records)."""
    c = np.asarray(codes, dtype=np.uint8)
    edges = np.flatnonzero(np.diff(c)) + 1
    starts = np.concatenate(([0], edges)); ends = np.concatenate((edges, [len(c)]))
    rec = np.zeros(len(starts), dtype=RUN_DT)
    rec['n'] = ends - starts; rec['v'] = c[starts]
    return len(starts), rec.tobytes()

def expand(rec, n=768):
    return np.repeat(rec['v'], rec['n'])[:n]

def write_script(out, gen, meta, fields):
    """fields: list (in field order) of lists of (vpos, (r, g, b, i), nruns, runbytes)."""
    body = bytearray()
    for lines in fields:
        body += struct.pack('<H', len(lines))
        for vpos, h, nruns, rb in lines:
            body += struct.pack('<HHHHHH', vpos, h[0], h[1], h[2], h[3], nruns) + rb
    mj = json.dumps(meta).encode('utf-8')
    data = b'FXS2' + struct.pack('<BHH', gen, len(fields), len(mj)) + mj + zlib.compress(bytes(body), 9)
    with open(out, 'wb') as f: f.write(data)
    return len(data)

def record(trace, f0, f1, out, gen, meta=None):
    raw = open(trace, 'rb').read()
    if raw[:2] == bytes([0x1f, 0x8b]): raw = gzip.decompress(raw)
    fields = {}
    pos = 9
    while pos < len(raw):
        tag = raw[pos:pos+1]; pos += 1
        if tag == b'L':
            field, vpos, r, g, b, i, n = struct.unpack_from('<IHHHHHH', raw, pos); pos += 16
            if f0 <= field <= f1:
                px = np.frombuffer(raw[pos:pos+n*4], dtype=np.uint32)
                nr, rb = rle_bytes(lines_of(px, gen))
                fields.setdefault(field, []).append((vpos, (r, g, b, i), nr, rb))
            pos += n*4
            if field > f1: break
        elif tag == b'E': pos += 13
        elif tag == b'I':
            field, nn, cnt = struct.unpack_from('<IBI', raw, pos); pos += 9 + cnt*4
        elif tag == b'O': pos += 28
    meta = dict(meta or {}); meta.setdefault('source', os.path.basename(trace)); meta.setdefault('t0', f0)
    size = write_script(out, gen, meta, [fields[f] for f in sorted(fields)])
    print('recorded %d fields (%d..%d), %d bytes -> %s' % (len(fields), min(fields), max(fields), size, out))

def load(path):
    d = open(path, 'rb').read()
    assert d[:4] == b'FXS2', 'not an FXS2 script'
    gen, nfields, ml = struct.unpack_from('<BHH', d, 4)
    meta = json.loads(d[9:9 + ml].decode('utf-8'))
    body = zlib.decompress(d[9 + ml:]); pos = 0; fields = []
    for _ in range(nfields):
        (nl,) = struct.unpack_from('<H', body, pos); pos += 2
        lines = []
        for _ in range(nl):
            vpos, r, g, b, i, nr = struct.unpack_from('<HHHHHH', body, pos); pos += 12
            rec = np.frombuffer(body, dtype=RUN_DT, count=nr, offset=pos); pos += 3 * nr
            lines.append((vpos, (r, g, b, i), rec))
        fields.append(lines)
    return gen, meta, fields

def remap_header(h, idx, m):
    """Rewrite the video-input mux nibbles (0..3) of EH1 (PV) / EH2 (AM, IS, BM) by the map m."""
    r, g, b, i = h
    def sub(word):                                     # bits 10-8 are the source; bit 11 is a flag of its own
        v = (word >> 8) & 0x7
        return (word & 0xF8FF) | (m[v] << 8) if v in m else word
    if idx == 2: r, g, b = sub(r), sub(g), sub(b)      # AM, IS, BM
    if idx == 1: g = sub(g)                            # PV
    return (r, g, b, i)

_lib = None
class HEADER(ctypes.Structure):
    _fields_ = [('r', ctypes.c_uint16), ('g', ctypes.c_uint16), ('b', ctypes.c_uint16), ('i', ctypes.c_uint16)]

def card_lib():
    global _lib
    if _lib is None:
        lib = ctypes.CDLL(r'C:\claude\toaster\NT-Toaster\libtoastercard\build\toastercard.dll')
        lib.tc_card_create.restype = ctypes.c_void_p; lib.tc_card_create.argtypes = [ctypes.c_int]
        lib.tc_card_destroy.argtypes = [ctypes.c_void_p]
        lib.tc_card_set_input.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p]
        lib.tc_card_line.argtypes = [ctypes.c_void_p, ctypes.c_int, HEADER, ctypes.c_void_p]
        lib.tc_card_end_field.argtypes = [ctypes.c_void_p]; lib.tc_card_end_field.restype = ctypes.c_int
        lib.tc_card_program.argtypes = [ctypes.c_void_p]; lib.tc_card_program.restype = ctypes.c_void_p
        lib.tc_card_preview.argtypes = [ctypes.c_void_p]; lib.tc_card_preview.restype = ctypes.c_void_p
        _lib = lib
    return _lib

def latch_active(card):
    lib = card_lib()
    if not hasattr(lib, '_regs_ready'):
        lib.tc_card_regs.argtypes = [ctypes.c_void_p]; lib.tc_card_regs.restype = ctypes.c_void_p
        for n in ('tc_am', 'tc_bm', 'tc_amwipe', 'tc_bmwipe'):
            getattr(lib, n).argtypes = [ctypes.c_void_p]; getattr(lib, n).restype = ctypes.c_int
        lib._regs_ready = True
    rg = lib.tc_card_regs(card)
    return (lib.tc_bm(rg) == 7 and lib.tc_bmwipe(rg)) or (lib.tc_am(rg) == 7 and lib.tc_amwipe(rg))

def crc_pic(ptr):
    return zlib.crc32(bytes((ctypes.c_uint32 * (752 * 480)).from_address(ptr))) & 0xFFFFFFFF

def play_fields(card, gen, fields, m=None, t0=0, O=None, out=None, quiet=True):
    """Feed script fields to a card; compare with output records O {field: (prog, prev, ...)} if given."""
    lib = card_lib(); pal = colours_for(gen)
    stats = dict(fields=0, frames=0, prog_ok=0, prev_ok=0)
    for k, lines in enumerate(fields):
        field = t0 + k
        for vpos, h, rec in lines:
            idx = ELH_TOP.get(h[0] >> 12)
            if idx is not None and m: h = remap_header(h, idx, m)
            codes = expand(rec)
            if m and gen == 0 and latch_active(card):
                # latch mode on the original card: R line = latch, G/B/I = source; inputs follow the buses
                lut = np.arange(16, dtype=np.uint8)
                for src, dst in m.items(): lut[1 | (src << 1)] = 1 | (dst << 1)
                codes = lut[codes]
            px = np.ascontiguousarray(pal[codes])
            lib.tc_card_line(card, vpos, HEADER(*h), px.ctypes.data)
        done = lib.tc_card_end_field(card); stats['fields'] += 1
        if done and O and field in O:
            stats['frames'] += 1
            gp, gv = crc_pic(lib.tc_card_program(card)), crc_pic(lib.tc_card_preview(card))
            stats['prog_ok'] += gp == O[field][0]; stats['prev_ok'] += gv == O[field][1]
            if not quiet and (gp != O[field][0] or gv != O[field][1]):
                print('field %d: Program %s Preview %s' % (field, 'ok' if gp == O[field][0] else 'BAD %08X/%08X' % (gp, O[field][0]), 'ok' if gv == O[field][1] else 'BAD %08X/%08X' % (gv, O[field][1])))
        if out and done:
            from PIL import Image
            os.makedirs(out, exist_ok=True)
            a = np.frombuffer(bytes((ctypes.c_uint32 * (752*480)).from_address(lib.tc_card_program(card))), dtype=np.uint32).reshape(480, 752)
            Image.fromarray(np.dstack([a & 255, (a >> 8) & 255, (a >> 16) & 255]).astype(np.uint8)).save(os.path.join(out, 'p%04d.png' % field))
    return stats

def align_parity(card, gen, t0, O):
    """Our frames complete at t0+1, t0+3, ...; insert a blank field if the trace's fall on the other phase."""
    if not O: return
    later = [f for f in O if f >= t0]
    if later and (t0 + 1 - min(later)) % 2:
        lib = card_lib(); blank = np.full(768, colours_for(gen)[0], dtype=np.uint32)
        for vpos in range(20, 305): lib.tc_card_line(card, vpos, HEADER(0, 0, 0, 0), blank.ctypes.data)
        lib.tc_card_end_field(card)

def play(script, trace=None, t0=0, indir=None, buses=None, out=None, quiet=False):
    gen, meta, fields = load(script)
    lib = card_lib(); card = lib.tc_card_create(gen); keep = []
    O = {}
    if trace:
        L, O, I = fxplay.load_trace(trace, t0, t0 + len(fields) + 2)
        for n, pic in I.items(): keep.append(pic); lib.tc_card_set_input(card, n & 3, pic.ctypes.data)
    if indir:
        from PIL import Image
        for n in range(4):
            p = os.path.join(indir, 'input%d.png' % (n + 1))
            if os.path.exists(p):
                a = np.asarray(Image.open(p).convert('RGB').resize((752, 480))).astype(np.uint32)
                pic = np.ascontiguousarray(a[:, :, 0] | (a[:, :, 1] << 8) | (a[:, :, 2] << 16) | 0xFF000000)
                keep.append(pic); lib.tc_card_set_input(card, n, pic.ctypes.data)
    m = {}
    if buses and meta.get('main') and meta.get('prev'):
        m = {int(meta['main']) - 1: buses[0] - 1, int(meta['prev']) - 1: buses[1] - 1}
    align_parity(card, gen, t0, O)
    stats = play_fields(card, gen, fields, m, t0, O, out, quiet)
    lib.tc_card_destroy(card)
    if not quiet: print(stats)
    return stats

if __name__ == '__main__':
    cmd = sys.argv[1]; args = sys.argv[2:]
    def opt(name, default=None, conv=str):
        if name in args:
            i = args.index(name); v = conv(args[i + 1]); del args[i:i + 2]; return v
        return default
    if cmd == 'record':
        gen = 0 if opt('--gen', 'original').startswith('orig') else 1
        record(args[0], int(args[1]), int(args[2]), args[3], gen)
    elif cmd == 'play':
        buses = opt('--buses'); buses = tuple(int(x) for x in buses.split(',')) if buses else None
        play(args[0], opt('--trace'), opt('--t0', 0, int), opt('--inputs'), buses, opt('--out'))
    elif cmd == 'info':
        gen, meta, fields = load(args[0])
        print('gen %d, %d fields, lines/field %d, meta %s' % (gen, len(fields), len(fields[0]), meta))
