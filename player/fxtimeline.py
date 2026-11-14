# SPDX-License-Identifier: GPL-3.0-or-later
"""Timeline of a batch trace: for every field, whether its header words / pixels differ from two fields
earlier and whether the emulator's Program / Preview pictures changed; printed as runs, with the ARexx
log's events placed on it. For seeing when an effect really starts and stops.

Usage: fxtimeline.py NAME [--fps 59.94]"""
import sys, os, gzip, re, struct, zlib
import numpy as np
name = sys.argv[1]
trace = r'C:\claude\toaster\work\traces\%s.tctr.gz' % name
log = r'C:\claude\toaster\work\traces\%s.log' % name
FPS = 59.94
f = gzip.open(trace, 'rb')
assert f.read(9)[:4] == b'TCTR'
hh = {}; ph = {}; O = {}; am = {}; nl = {}; elh = {}
cur = None; H = []; P = 0
def fin():
    if cur is None: return
    hh[cur] = zlib.crc32(b''.join(H)); ph[cur] = P; nl[cur] = len(H)
while True:
    tag = f.read(1)
    if not tag: break
    if tag == b'L':
        hdr = f.read(16)
        if len(hdr) < 16: break
        field, vpos, r, g, b, i, n = struct.unpack('<IHHHHHH', hdr)
        raw = f.read(n * 4)
        if field != cur:
            fin(); cur = field; H = []; P = 0
        H.append(hdr[4:14]); P = zlib.crc32(raw, P)
        if (r >> 12) == 0xA and (g >> 12) == 0xF: elh.setdefault(field, []).append((vpos, r, g, b, i))
    elif tag == b'E': f.read(13)
    elif tag == b'I':
        field, nn, cnt = struct.unpack('<IBI', f.read(9)); f.read(cnt * 4)
    elif tag == b'O':
        v = struct.unpack('<I6I', f.read(28)); O[v[0]] = v[1:3]
fin(); f.close()
ks = sorted(hh)
print('fields %d..%d, lines per field %s, output records %d' % (ks[0], ks[-1], sorted(set(nl.values())), len(O)))
# flags per field
flags = {}
lastO = None
for k in ks:
    s = ''
    if k - 2 in hh and hh[k] != hh[k - 2]: s += 'H'
    if k - 2 in ph and ph[k] != ph[k - 2]: s += 'p'
    if k in O:
        if lastO is not None and O[k][0] != lastO[0]: s += 'G'
        if lastO is not None and O[k][1] != lastO[1]: s += 'V'
        lastO = O[k]
    flags[k] = s
# EH2-looking lines: first few distinct
seen = []
for k in sorted(elh):
    for e in elh[k]:
        key = e[1:]
        if key not in seen:
            seen.append(key); print('field %d vpos %d: EH2-like header %04X %04X %04X %04X' % ((k, e[0]) + key))
        if len(seen) > 12: break
# calibration guess: first change of the A-bus nibble in EH2-like lines from 0 to 1
calf = None; prev = None
for k in sorted(elh):
    a = (elh[k][0][1] >> 8) & 0xF
    if prev == 0 and a == 1 and calf is None: calf = k
    prev = a
events = []
cal = None
for line in open(log, encoding='latin1').read().splitlines():
    m = re.match(r'CAL\s+([\d.]+)', line)
    if m: cal = float(m.group(1))
    m = re.match(r'FX\s+(\S+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)', line)
    if m:
        c = m.group(1); t = [float(x) for x in m.groups()[1:]]
        for nm, tt in zip(('reset', 'grid', 'grid+', 'AUTO', 'AUTO returned', 'status returned'), t): events.append((tt, '%s %s' % (c, nm)))
print('calibration field (A bus 0 -> 1):', calf, ' CAL log time', cal)
off = (calf - cal * FPS) if calf is not None and cal is not None else 0
ev = {}
for tt, nm in events: ev.setdefault(int(round(tt * FPS + off)), []).append(nm)
# print runs
run = None; start = None
def flush(end):
    if run is not None: print('  %6d..%-6d %4d fields  %s' % (start, end, end - start + 1, run or '-'))
for k in ks:
    if k in ev:
        flush(k - 1); run = None
        print('%d: %s' % (k, '; '.join(ev[k])))
    if flags[k] != run:
        flush(k - 1); run = flags[k]; start = k
flush(ks[-1])
