# SPDX-License-Identifier: GPL-3.0-or-later
"""Find the effect header bursts in a 2.0 trace: fields whose lines 21..26 carry the six ELH words.
Usage: fxsched.py TRACE.gz [FROM TO]
Prints field, decoded muxes (AM BM PV), CDS, and whether it is a start (CDS != Cd) or end burst."""
import sys, gzip, struct
path = sys.argv[1]; f0 = int(sys.argv[2]) if len(sys.argv) > 2 else 0; f1 = int(sys.argv[3]) if len(sys.argv) > 3 else 1 << 30
raw = open(path, 'rb').read()
if raw[:2] == b'\x1f\x8b': raw = gzip.decompress(raw)
CDS = ['Quaf', 'PixelSw', 'TransQuad', 'LumKey', 'Dibgr', 'Dib', 'RgQuad', 'Cd']
pos = 9; cur = None; elh = {}
def flush(field):
    if field is None or not (f0 <= field <= f1) or len(elh) < 4: return
    e = elh
    eh = lambda i: e.get(i, (0, 0, 0, 0))
    am = (eh(2)[0] >> 8) & 0xF; is_ = (eh(2)[1] >> 8) & 0xF; bm = (eh(2)[2] >> 8) & 0xF
    pv = (eh(1)[1] >> 8) & 0xF; lk = (eh(1)[0] >> 8) & 0xF
    cd = ((eh(4)[1] >> 8) & 0xF) << 4 | ((eh(4)[0] >> 8) & 0xF); cds = CDS[(eh(4)[2] >> 8) & 7]
    eh0 = eh(0); obr = (eh0[0] >> 8) & 1; g = (eh0[1] >> 8) & 0xF
    print('field %d: AM=%X BM=%X PV=%X IS=%X LK=%X CD=%02X CDS=%-6s OBR=%d LINP=%d ABSE=%d WERB=%d  %s' % (
        field, am, bm, pv, is_, lk, cd, cds, obr, (g >> 2) & 1, (g >> 1) & 1, g & 1, 'START' if cds != 'Cd' else 'end/idle'))
while pos < len(raw):
    tag = raw[pos:pos+1]; pos += 1
    if tag == b'L':
        field, vpos, r, g, b, i, n = struct.unpack_from('<IHHHHHH', raw, pos); pos += 16 + n*4
        if field != cur:
            flush(cur); cur = field; elh = {}
            if field > f1: break
        top = r >> 12
        idx = {8: 0, 4: 1, 0xA: 2, 6: 3, 9: 4, 5: 5, 0xB: 6, 7: 7}.get(top)
        if idx is not None and 21 <= vpos <= 26: elh[idx] = (r, g, b, i)
    elif tag == b'E': pos += 13
    elif tag == b'I':
        field, nn, cnt = struct.unpack_from('<IBI', raw, pos); pos += 9 + cnt*4
    elif tag == b'O': pos += 28
flush(cur)
