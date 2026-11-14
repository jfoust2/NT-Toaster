# SPDX-License-Identifier: GPL-3.0-or-later
"""Feed the first N fields of a v2 trace into the card and print its stats/regs (debug aid)."""
import ctypes, struct, sys, gzip, os, zlib
here = os.path.dirname(os.path.abspath(__file__))
lib = ctypes.CDLL(os.path.join(here, '..', 'build', 'toastercard.dll'))
class HEADER(ctypes.Structure):
    _fields_ = [('r', ctypes.c_uint16), ('g', ctypes.c_uint16), ('b', ctypes.c_uint16), ('i', ctypes.c_uint16)]
class Stats(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint64) for n in ('fields', 'elh_lines', 'write_lines', 'read_requests', 'record_fields', 'frames')]
lib.tc_card_create.restype = ctypes.c_void_p; lib.tc_card_create.argtypes = [ctypes.c_int]
lib.tc_card_line.argtypes = [ctypes.c_void_p, ctypes.c_int, HEADER, ctypes.c_void_p]
lib.tc_card_end_field.argtypes = [ctypes.c_void_p]
lib.tc_card_stats.argtypes = [ctypes.c_void_p]; lib.tc_card_stats.restype = Stats
lib.tc_card_banks.argtypes = [ctypes.c_void_p]; lib.tc_card_banks.restype = ctypes.c_void_p
class Info(ctypes.Structure):
    _fields_ = [(n, ctypes.c_int) for n in ('kind','index','line','high_nibble','pixel','complemented')]
for n in ('tc_werb','tc_abse','tc_obr','tc_lust'):
    getattr(lib, n).argtypes = [ctypes.c_void_p]; getattr(lib, n).restype = ctypes.c_int
lib.tc_card_regs.argtypes = [ctypes.c_void_p]; lib.tc_card_regs.restype = ctypes.c_void_p
lib.tc_header_kind.argtypes = [HEADER, ctypes.POINTER(Info)]; lib.tc_header_kind.restype = None
raw = open(sys.argv[1], 'rb').read()
if raw[:2] == b'\x1f\x8b': raw = gzip.decompress(raw)
upto = int(sys.argv[2]); frm = int(sys.argv[3]) if len(sys.argv) > 3 else upto - 3
ver, lp, ecs = struct.unpack_from('<HHB', raw, 4)
card = lib.tc_card_create(0 if ecs else 1)
pos = 9; cur = None; kinds = {}; shown = 0
buf = (ctypes.c_uint32 * lp)()
while pos < len(raw):
    tag = raw[pos:pos+1]; pos += 1
    if tag == b'L':
        field, vpos, r, g, b, i, n = struct.unpack_from('<IHHHHHH', raw, pos); pos += 16
        if field > upto: break
        if cur is not None and field != cur:
            lib.tc_card_end_field(card)
            if cur >= frm:
                st = lib.tc_card_stats(card); rg = lib.tc_card_regs(card)
                print('after field %d: writes %d recfields %d WERB %d ABSE %d OBR %d LUST %d' % (cur, st.write_lines, st.record_fields, lib.tc_werb(rg), lib.tc_abse(rg), lib.tc_obr(rg), lib.tc_lust(rg)))
        cur = field
        ctypes.memmove(buf, raw[pos:pos + n*4], min(n, lp)*4); pos += n*4
        h = HEADER(r, g, b, i)
        info = Info(); lib.tc_header_kind(h, ctypes.byref(info)); k = info.kind
        if field >= frm:
            kinds[k] = kinds.get(k, 0) + 1
            if k == 2 and shown < 12:
                px = list(buf[:8]); shown += 1
                print('field %d vpos %d hdr R=%04X G=%04X B=%04X I=%04X kind %d first px %s' % (field, vpos, r, g, b, i, k, ['%08X' % p for p in px]))
        lib.tc_card_line(card, vpos, h, buf)
    elif tag == b'E': pos += 13
    elif tag == b'O': pos += 28
lib.tc_card_end_field(card)
s = lib.tc_card_stats(card)
print('stats', {n: getattr(s, n) for n, _ in Stats._fields_})
print('kinds in last 3 fields', kinds)
ptr = lib.tc_card_banks(card); total = 2*2*512*lp
data = bytes((ctypes.c_uint8 * total).from_address(ptr))
print('bank crcs', ['%08X' % (zlib.crc32(data[k*512*lp:(k+1)*512*lp]) & 0xFFFFFFFF) for k in range(4)])
