# SPDX-License-Identifier: GPL-3.0-or-later
"""FXS3 effect field scripts: the FXS2 idea (see fxs.py) extended for the 4000 card.

File: 'FXS3' | u8 gen (0 original, 1 4000) | u8 run format | u16 nfields | u16 metalen | meta JSON |
      zlib( per field: u16 nlines, per line: u16 vpos, 4 x u16 hdr, u16 nruns, runs )
  run format 0: a run is (u16 count, u8 card code)      - pixels regenerated from canonical colours
  run format 1: a run is (u16 count, u32 RGBA pixel)    - the slot pixel itself (4000 card: its blocks read
                different colour bits, and its effects put full-colour Amiga graphics on the video)
  nruns = 0xFFFF: the line's pixels are those of the same line (by position) of the previous field,
  nruns = 0xFFFE: of the field before that (interlaced pictures repeat every second field).

A "packed field" here is a list of (vpos, (r, g, b, i), nruns, runbytes).
"""
import os, sys, json, struct, zlib, ctypes
import numpy as np

RUN1 = np.dtype([('n', '<u2'), ('px', '<u4')])       # packed: 6 bytes
SAME_PREV, SAME_PREV2 = 0xFFFF, 0xFFFE

def rle_pixels(px):
    """Run-length code a line of RGBA pixels -> (run count, bytes of (u16 count, u32 pixel) records)."""
    px = np.asarray(px, dtype=np.uint32)
    edges = np.flatnonzero(np.diff(px)) + 1
    starts = np.concatenate(([0], edges)); ends = np.concatenate((edges, [len(px)]))
    rec = np.zeros(len(starts), dtype=RUN1)
    rec['n'] = ends - starts; rec['px'] = px[starts]
    return len(starts), rec.tobytes()

def expand_pixels(rb, n=768):
    rec = np.frombuffer(rb, dtype=RUN1)
    out = np.repeat(rec['px'], rec['n'])
    if len(out) < n: out = np.concatenate((out, np.full(n - len(out), out[-1] if len(out) else 0, dtype=np.uint32)))
    return np.ascontiguousarray(out[:n])

def write_script(out, gen, meta, fields, runfmt=1):
    """fields: packed fields in order. Lines identical to the previous field's (or the one before) become references."""
    body = bytearray()
    for k, lines in enumerate(fields):
        body += struct.pack('<H', len(lines))
        p1 = fields[k - 1] if k >= 1 else None; p2 = fields[k - 2] if k >= 2 else None
        for j, (vpos, h, nruns, rb) in enumerate(lines):
            ref = None
            if nruns > 2:                                  # a reference costs nothing; tiny lines are not worth it
                if p1 is not None and j < len(p1) and p1[j][3] == rb: ref = SAME_PREV
                elif p2 is not None and j < len(p2) and p2[j][3] == rb: ref = SAME_PREV2
            if ref: body += struct.pack('<HHHHHH', vpos, h[0], h[1], h[2], h[3], ref)
            else: body += struct.pack('<HHHHHH', vpos, h[0], h[1], h[2], h[3], nruns) + rb
    mj = json.dumps(meta).encode('utf-8')
    data = b'FXS3' + struct.pack('<BBHH', gen, runfmt, len(fields), len(mj)) + mj + zlib.compress(bytes(body), 6)
    with open(out, 'wb') as f: f.write(data)
    return len(data)

def load(path):
    """-> gen, runfmt, meta, packed fields (references resolved)."""
    d = open(path, 'rb').read()
    assert d[:4] == b'FXS3', 'not an FXS3 script'
    gen, runfmt, nfields, ml = struct.unpack_from('<BBHH', d, 4)
    meta = json.loads(d[10:10 + ml].decode('utf-8'))
    body = zlib.decompress(d[10 + ml:]); pos = 0; fields = []
    rs = 6 if runfmt else 3
    for k in range(nfields):
        (nl,) = struct.unpack_from('<H', body, pos); pos += 2
        lines = []
        for j in range(nl):
            vpos, r, g, b, i, nr = struct.unpack_from('<HHHHHH', body, pos); pos += 12
            if nr >= SAME_PREV2:
                src = fields[k - (1 if nr == SAME_PREV else 2)][j]
                lines.append((vpos, (r, g, b, i), src[2], src[3]))
            else:
                lines.append((vpos, (r, g, b, i), nr, body[pos:pos + nr * rs])); pos += nr * rs
        fields.append(lines)
    return gen, runfmt, meta, fields

class HEADER(ctypes.Structure):
    _fields_ = [('r', ctypes.c_uint16), ('g', ctypes.c_uint16), ('b', ctypes.c_uint16), ('i', ctypes.c_uint16)]

_lib = None
def card_lib():
    global _lib
    if _lib is None:
        lib = ctypes.CDLL(r'C:\claude\toaster\NT-Toaster\libtoastercard\build\toastercard.dll')
        lib.tc_card_create.restype = ctypes.c_void_p; lib.tc_card_create.argtypes = [ctypes.c_int]
        lib.tc_card_destroy.argtypes = [ctypes.c_void_p]
        lib.tc_card_set_input.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p]
        lib.tc_card_line.argtypes = [ctypes.c_void_p, ctypes.c_int, HEADER, ctypes.c_void_p]
        lib.tc_card_end_field.argtypes = [ctypes.c_void_p]; lib.tc_card_end_field.restype = ctypes.c_int
        lib.tc_card_settle.argtypes = [ctypes.c_void_p]
        lib.tc_card_program.argtypes = [ctypes.c_void_p]; lib.tc_card_program.restype = ctypes.c_void_p
        lib.tc_card_preview.argtypes = [ctypes.c_void_p]; lib.tc_card_preview.restype = ctypes.c_void_p
        lib.tc_fx_load_file.restype = ctypes.c_void_p; lib.tc_fx_load_file.argtypes = [ctypes.c_char_p]
        lib.tc_fx_free.argtypes = [ctypes.c_void_p]
        lib.tc_fx_fields.argtypes = [ctypes.c_void_p]; lib.tc_fx_fields.restype = ctypes.c_int
        lib.tc_fx_play_field.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
        lib.tc_fx_play_field.restype = ctypes.c_int
        _lib = lib
    return _lib

def crc_pic(ptr):
    return zlib.crc32(bytes((ctypes.c_uint32 * (752 * 480)).from_address(ptr))) & 0xFFFFFFFF

def play_packed(card, lines):
    """Feed one packed field (run format 1) to a card; returns tc_card_end_field's result."""
    lib = card_lib()
    for vpos, h, nruns, rb in lines:
        px = expand_pixels(rb)
        lib.tc_card_line(card, vpos, HEADER(*h), px.ctypes.data)
    return lib.tc_card_end_field(card)

if __name__ == '__main__':
    gen, runfmt, meta, fields = load(sys.argv[1])
    raw = sum(len(l[3]) for f in fields for l in f)
    print('gen %d, run format %d, %d fields, %d lines in field 0, %d run bytes resolved, file %d bytes\nmeta %s'
          % (gen, runfmt, len(fields), len(fields[0]) if fields else 0, raw, os.path.getsize(sys.argv[1]), meta))
