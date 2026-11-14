# SPDX-License-Identifier: GPL-3.0-or-later
"""Replay a Copperline Toaster field trace (v2) into libtoastercard and compare CRCs.

Usage: replay.py TRACE.gz [--gen original|4000] [--inputs DIR] [--max-fields N] [--verbose] [--dump-frames f1,f2 --dump-dir DIR]
  'I' records in the trace (input pictures as the emulator's Vid muxes delivered them) set the inputs.
  --inputs DIR   PNGs named input1.png .. input4.png (640x480 or 752x480) used as the four inputs,
                 fitted to 752x480 the way the emulator fits a 4:3 still. Without them, inputs are
                 black and only frames whose buses do not show an input are compared.

For each 'O' record (one per composed frame) the bank CRCs are compared always; the Program and
Preview CRCs are compared when the frame's sources are known (no Vid mux involved, or inputs given).
"""
import ctypes, os, struct, sys, gzip, zlib
import numpy as np

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(here, '..', '..', '..', 'tools'))
lib = ctypes.CDLL(os.path.join(here, '..', 'build', 'toastercard.dll'))
class HEADER(ctypes.Structure):
    _fields_ = [('r', ctypes.c_uint16), ('g', ctypes.c_uint16), ('b', ctypes.c_uint16), ('i', ctypes.c_uint16)]
lib.tc_card_create.restype = ctypes.c_void_p; lib.tc_card_create.argtypes = [ctypes.c_int]
lib.tc_card_destroy.argtypes = [ctypes.c_void_p]
lib.tc_card_set_input.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p]
lib.tc_card_line.argtypes = [ctypes.c_void_p, ctypes.c_int, HEADER, ctypes.c_void_p]
lib.tc_card_end_field.argtypes = [ctypes.c_void_p]; lib.tc_card_end_field.restype = ctypes.c_int
lib.tc_card_program.argtypes = [ctypes.c_void_p]; lib.tc_card_program.restype = ctypes.c_void_p
lib.tc_card_preview.argtypes = [ctypes.c_void_p]; lib.tc_card_preview.restype = ctypes.c_void_p
lib.tc_card_banks.argtypes = [ctypes.c_void_p]; lib.tc_card_banks.restype = ctypes.c_void_p
lib.tc_card_settle.argtypes = [ctypes.c_void_p]
lib.tc_card_banks_raw.argtypes = [ctypes.c_void_p]; lib.tc_card_banks_raw.restype = ctypes.c_void_p
lib.tc_card_regs.argtypes = [ctypes.c_void_p]; lib.tc_card_regs.restype = ctypes.c_void_p
lib.tc_am.argtypes = lib.tc_bm.argtypes = lib.tc_pv.argtypes = [ctypes.c_void_p]

W, H, LP, LINES = 752, 480, 768, 512

def crc_pic(ptr):
    buf = (ctypes.c_uint32 * (W * H)).from_address(ptr)
    return zlib.crc32(bytes(buf)) & 0xFFFFFFFF
def crc_banks(ptr):
    # tc_framestore: data[bank][comp][line][sample] contiguous
    total = 2 * 2 * LINES * LP
    buf = (ctypes.c_uint8 * total).from_address(ptr)
    raw = bytes(buf)
    out = []
    for bank in range(2):
        for comp in range(2):
            off = (bank * 2 + comp) * LINES * LP
            out.append(zlib.crc32(raw[off:off + LINES * LP]) & 0xFFFFFFFF)
    return out

args = sys.argv[1:]
verbose = '--verbose' in args
maxf = int(args[args.index('--max-fields') + 1]) if '--max-fields' in args else None
dump_frames = set()
dump_dir = '.'
if '--dump-frames' in args:
    i = args.index('--dump-frames'); dump_frames = set(int(x) for x in args[i + 1].split(',')); del args[i:i + 2]
if '--dump-dir' in args:
    i = args.index('--dump-dir'); dump_dir = args[i + 1]; del args[i:i + 2]
raw = open(args[0], 'rb').read()
if raw[:2] == b'\x1f\x8b':
    raw = gzip.decompress(raw)
assert raw[:4] == b'TCTR'
ver, line_pixels, ecs = struct.unpack_from('<HHB', raw, 4)
assert ver == 2, 'need a v2 trace (RGBA pixels)'
gen = 0 if ecs else 1
if '--gen' in args:
    i = args.index('--gen'); gen = 0 if args[i + 1].lower().startswith('orig') else 1; del args[i:i + 2]
# Traces made before 2026-11-12 carry the 4000 flag whatever the config said (the fork wrote the
# header before the config chose the card); replay those of the 1990 card with --gen original.
card = lib.tc_card_create(gen)
inputs = []
if '--inputs' in args:
    from PIL import Image
    d = args[args.index('--inputs') + 1]
    for n in range(4):
        p = os.path.join(d, 'input%d.png' % (n + 1))
        if os.path.exists(p):
            im = Image.open(p).convert('RGB').resize((W, H), Image.BILINEAR)
            a = np.asarray(im).astype(np.uint32)
            pic = np.ascontiguousarray(a[:, :, 0] | (a[:, :, 1] << 8) | (a[:, :, 2] << 16) | 0xFF000000)
            inputs.append(pic); lib.tc_card_set_input(card, n, pic.ctypes.data)
        else:
            inputs.append(None)

pos = 9
cur_field = None
pending_o = None
stats = dict(fields=0, frames=0, bank_ok=0, bank_bad=0, out_ok=0, out_bad=0, out_skipped=0)
first_bad = []
line_buf = (ctypes.c_uint32 * LP)()
def end_field():
    lib.tc_card_end_field(card)
    stats['fields'] += 1
while pos < len(raw):
    tag = raw[pos:pos+1]; pos += 1
    if tag == b'L':
        field, vpos, r, g, b, i, n = struct.unpack_from('<IHHHHHH', raw, pos); pos += 16
        if cur_field is not None and field != cur_field:
            end_field()
            if maxf and stats['fields'] >= maxf: break
        cur_field = field
        ctypes.memmove(line_buf, raw[pos:pos + n * 4], min(n, LP) * 4); pos += n * 4
        lib.tc_card_line(card, vpos, HEADER(r, g, b, i), line_buf)
    elif tag == b'E':
        pos += 13
    elif tag == b'I':
        field, n, cnt = struct.unpack_from('<IBI', raw, pos); pos += 9
        pic = np.frombuffer(raw[pos:pos + cnt * 4], dtype=np.uint32).copy(); pos += cnt * 4
        if cnt == W * H:
            while len(inputs) < 4: inputs.append(None)
            inputs[n & 3] = pic
            lib.tc_card_set_input(card, n & 3, pic.ctypes.data)
    elif tag == b'O':
        vals = struct.unpack_from('<I6I', raw, pos); pos += 28
        field = vals[0]
        # the emulator composes at the end of the field's scan; our lines of this field are all in,
        # so end the field now and compare
        # The emulator encodes pending grabs, takes the CRCs, then records this field's input;
        # so settle before ending the field and read the banks without settling after it.
        lib.tc_card_settle(card)
        if cur_field == field:
            end_field(); cur_field = None
        stats['frames'] += 1
        got_banks = crc_banks(lib.tc_card_banks_raw(card))
        want_banks = list(vals[3:7])
        if got_banks == want_banks: stats['bank_ok'] += 1
        else:
            stats['bank_bad'] += 1
            if len(first_bad) < 5: first_bad.append(('bank', field, ['%08X' % x for x in got_banks], ['%08X' % x for x in want_banks]))
        regs = lib.tc_card_regs(card)
        muxes = (lib.tc_am(regs), lib.tc_bm(regs), lib.tc_pv(regs))
        uses_input = any(m <= 3 for m in muxes)
        if uses_input and not inputs:
            stats['out_skipped'] += 1
        else:
            gp, gv = crc_pic(lib.tc_card_program(card)), crc_pic(lib.tc_card_preview(card))
            if (gp, gv) == (vals[1], vals[2]): stats['out_ok'] += 1
            else:
                stats['out_bad'] += 1
                if len(first_bad) < 5: first_bad.append(('out', field, '%08X/%08X' % (gp, gv), '%08X/%08X' % (vals[1], vals[2]), muxes))
        if verbose:
            okb = got_banks == want_banks
            oko = 'skip' if (uses_input and not inputs) else ('ok' if (gp, gv) == (vals[1], vals[2]) else 'BAD')
            extra = ''
            if not okb: extra += ' banks got %s want %s' % (' '.join('%08X' % x for x in got_banks), ' '.join('%08X' % x for x in want_banks))
            if oko == 'BAD': extra += ' prog %08X/%08X prev %08X/%08X muxes %s' % (gp, vals[1], gv, vals[2], muxes)
            print('field %d banks %s outputs %s%s' % (field, 'ok' if okb else 'BAD', oko, extra))
        if field in dump_frames:
            from PIL import Image
            for name, ptr in (('program', lib.tc_card_program(card)), ('preview', lib.tc_card_preview(card))):
                a = np.frombuffer(bytes((ctypes.c_uint32 * (W * H)).from_address(ptr)), dtype=np.uint32).reshape(H, W)
                rgb = np.dstack([(a & 255), (a >> 8) & 255, (a >> 16) & 255]).astype(np.uint8)
                Image.fromarray(rgb).save(os.path.join(dump_dir, 'c-%s-%d.png' % (name, field)))
    else:
        raise ValueError('bad tag %r at %d' % (tag, pos - 1))
print(stats)
for b in first_bad: print('first mismatch:', b)
lib.tc_card_destroy(card)
