# SPDX-License-Identifier: GPL-3.0-or-later
"""Split a batch trace (fxbatch.py) into one field script per effect and verify each by playback.

Usage: fxsplit.py NAME [--out DIR] [--inputs DIR] [--bursts]
  NAME = fx20-<PAGE>-<SPEED>[-tag]; reads C:/claude/toaster/work/traces/NAME.tctr.gz and NAME.log.

The trace is streamed once. Log times (elapsed seconds, 1/100 s) are mapped to fields through the
calibration marker (CAL: M002 issued -> the first header burst with AM = input 2). Each effect gets:
  select part: the fields around the GRID selection that carry header bursts (may be empty),
  run part:    from 3 fields before AUTO was issued to 10 after it returned.
The script file is DIR/<cell>_<name>.<speed>.fxs with meta select_fields = length of the select part.
Verification: (1) each script alone on a fresh card, (2) the whole captured window in sequence on one
card (idle fields and bus resets included), both against the emulator's output CRCs."""
import sys, os, gzip, json, re, struct, zlib
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fxs

args = sys.argv[1:]
def opt(name, default=None):
    if name in args:
        i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v
    return default
outdir = opt('--out', r'C:\claude\toaster\NT-Toaster\player\scripts\2.0')
indir = opt('--inputs', r'C:\claude\toaster\work\traces\in20')
show_bursts = '--bursts' in args
if show_bursts: args.remove('--bursts')
name = args[0]
trace = r'C:\claude\toaster\work\traces\%s.tctr.gz' % name
log = r'C:\claude\toaster\work\traces\%s.log' % name
speed = name.split('-')[2]
GEN = 0
FPS = 59.94

# --- the ARexx log
effects = []; cal = None
for line in open(log, encoding='latin1').read().splitlines():
    m = re.match(r'CAL\s+([\d.]+)', line)
    if m: cal = float(m.group(1)); continue
    m = re.match(r'FX\s+(\S+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+(?:sped\s+(\S+)\s+)?main\s+(\S+)\s+prev\s+(\S+)\s+name\s*(.*)', line)
    if m:
        effects.append(dict(cell=m.group(1), tg0=float(m.group(2)), tg1=float(m.group(3)), ta0=float(m.group(4)), ta1=float(m.group(5)),
                            sped=m.group(6), main=m.group(7), prev=m.group(8), name=m.group(9).strip()))
if '--name' in args:
    _n = args[args.index('--name') + 1]; del args[args.index('--name'):args.index('--name') + 2]
    for e in effects: e['name'] = _n
held = {}                                               # cells the capture had to release with a mouse button: they hold
for line in open(log).read().splitlines():
    if line.startswith('HELD '):
        for c, h in re.findall(r'([A-Z]\d\d):(.*?)(?=\s[A-Z]\d\d:|$)', line[5:].strip()): held[c] = h.strip()
print('%d effects in the log, calibration at %s s' % (len(effects), cal))
if not effects or cal is None: sys.exit(1)

# --- stream the trace: RLE lines of every field, header bursts, output and input records
CDS = ['Quaf', 'PixelSw', 'TransQuad', 'LumKey', 'Dibgr', 'Dib', 'RgQuad', 'Cd']
fields = {}; bwords = {}; O = {}; I = {}
head2 = open(trace, 'rb').read(2)
f = gzip.open(trace, 'rb') if head2 == bytes([0x1f, 0x8b]) else open(trace, 'rb')
assert f.read(9)[:4] == b'TCTR'
while True:
    try: tag = f.read(1)
    except EOFError: tag = None                          # the capture was stopped while the trace was still being written
    if not tag: break
    if tag == b'L':
        try:
            field, vpos, r, g, b, i, n = struct.unpack('<IHHHHHH', f.read(16))
            px = np.frombuffer(f.read(n * 4), dtype=np.uint32)
        except (EOFError, struct.error, ValueError): break
        nr, rb = fxs.rle_bytes(fxs.lines_of(px, GEN))
        fields.setdefault(field, []).append((vpos, (r, g, b, i), nr, rb))
        if 21 <= vpos <= 26 and (r >> 12) in fxs.ELH_TOP:
            bwords.setdefault(field, {})[fxs.ELH_TOP[r >> 12]] = (r, g, b, i)
    elif tag == b'E': f.read(13)
    elif tag == b'I':
        field, nn, cnt = struct.unpack('<IBI', f.read(9)); pic = f.read(cnt * 4)
        if cnt == 752 * 480: I.setdefault(nn, []).append((field, np.frombuffer(pic, dtype=np.uint32).copy()))
    elif tag == b'O':
        vals = struct.unpack('<I6I', f.read(28)); O[vals[0]] = vals[1:]
f.close()
burst_fields = sorted(k for k, v in bwords.items() if len(v) >= 3)
print('trace: %d fields (%d..%d), %d burst fields, %d output records' % (len(fields), min(fields), max(fields), len(burst_fields), len(O)))

def describe(field):
    e = bwords.get(field, {}); z = (0, 0, 0, 0)
    return '%s AM=%X BM=%X PV=%X IS=%X' % (CDS[(e.get(4, z)[2] >> 8) & 7] if 4 in e else '-', (e.get(2, z)[0] >> 8) & 0xF, (e.get(2, z)[2] >> 8) & 0xF, (e.get(1, z)[1] >> 8) & 0xF, (e.get(2, z)[1] >> 8) & 0xF)

# --- calibration: the first burst that puts AM on input 2 (M002)
cal_field = next((k for k in burst_fields if 2 in bwords[k] and ((bwords[k][2][0] >> 8) & 0xF) == 1), None)
if cal_field is None: print('calibration burst not found'); sys.exit(1)
off = cal_field - cal * FPS
print('calibration: M002 burst at field %d -> field = t * %.2f + %.1f' % (cal_field, FPS, off))
def fld(t): return int(round(t * FPS + off))

def find_hold(recs):
    """A holding effect: the longest stretch where the fields repeat with some period P (at least 3 periods and
    90 fields). Returns (start, period, end): fields [start, start+P) repeat; the off part begins at `end`."""
    H = [zlib.crc32(b''.join(struct.pack('<H4H', v, *h) + rb for v, h, nr, rb in r)) for r in recs]
    N = len(H); best = None
    for P in range(1, min(800, N // 3) + 1):
        run = 0; start = 0
        for k in range(N - P):
            if H[k] == H[k + P]:
                if run == 0: start = k
                run += 1
                cover = run + P
                if best is None or cover > best[0] + P: best = (cover, start, P)
            else: run = 0
    if best is None: return None
    cover, start, P = best
    if cover < max(3 * P, 90): return None
    return (start, P, start + cover)

# --- cut the scripts
os.makedirs(outdir, exist_ok=True)
def safe(s): return re.sub(r'[^A-Za-z0-9_.+-]+', '_', s).strip('_') or 'unnamed'
for e in effects:
    g0, g1 = fld(e['tg0']) - 2, fld(e['tg1']) + 4
    a0, a1 = fld(e['ta0']) - 3, fld(e['ta1']) + 10
    # In the canonical state the Switcher sends nothing at selection time; what looked like a select
    # burst was the transition's own first burst seen through an overlapping window. No select part.
    gb = []
    sel = []
    run = list(range(a0, a1 + 1))
    if any(k not in fields for k in sel + run):
        e['status'] = 'fields missing in trace'; continue
    e['sel'] = sel; e['run'] = run
    e['bursts'] = ['select+%d %s' % (b - sel[0], describe(b)) for b in gb] + ['run+%d %s' % (b - a0, describe(b)) for b in burst_fields if a0 <= b <= a1]
    meta = dict(name=e['name'], cell=e['cell'], speed=speed, main=e['main'], prev=e['prev'], source=name, t0=a0,
                select_fields=len(sel), fields=len(sel) + len(run), system='Toaster 2.0, original card')
    if e.get('sped') in ('-1', '0', '1'): meta['default_speed'] = int(e['sped'])
    if e['cell'] in held:
        h = find_hold([fields[k] for k in run])
        if h: meta['hold_start'], meta['hold_period'], meta['hold_end'] = h; meta['held_by'] = held[e['cell']]; e['hold'] = h
        else: e['hold'] = 'no repeating hold found'
    e['path'] = os.path.join(outdir, '%s_%s.%s.fxs' % (e['cell'], safe(e['name']), speed))
    e['bytes'] = fxs.write_script(e['path'], GEN, meta, [fields[k] for k in sel + run])
    e['status'] = 'ok'

# --- verify
lib = fxs.card_lib()
def set_inputs(card, upto, keep):
    from PIL import Image
    for n in range(4):
        p = os.path.join(indir, 'input%d.png' % (n + 1))
        if os.path.exists(p):
            a = np.asarray(Image.open(p).convert('RGB').resize((752, 480))).astype(np.uint32)
            pic = np.ascontiguousarray(a[:, :, 0] | (a[:, :, 1] << 8) | (a[:, :, 2] << 16) | 0xFF000000)
            keep.append(pic); lib.tc_card_set_input(card, n, pic.ctypes.data)
    for nn, lst in I.items():
        pics = [p for fld_, p in lst if fld_ <= upto] or [lst[0][1]]
        keep.append(pics[-1]); lib.tc_card_set_input(card, nn & 3, pics[-1].ctypes.data)
def as_lines(k): return [(v, h, np.frombuffer(rb, dtype=fxs.RUN_DT)) for v, h, nr, rb in fields[k]]

# (1) alone: select part then run part on a fresh card
for e in effects:
    if e.get('status') != 'ok': continue
    card = lib.tc_card_create(GEN); keep = []
    set_inputs(card, e['run'][0], keep)
    if e['sel']: fxs.play_fields(card, GEN, [as_lines(k) for k in e['sel']], None, e['sel'][0], None)
    fxs.align_parity(card, GEN, e['run'][0] + (len(e['sel']) % 2), O) if False else None
    # keep the card's frame phase equal to the emulator's for the run part
    st = dict(frames=0, prog_ok=0, prev_ok=0)
    done_phase = None
    for k in e['run']:
        s1 = fxs.play_fields(card, GEN, [as_lines(k)], None, k, O)
        for key in st: st[key] += s1[key]
    if st['frames'] == 0:      # our frame phase is opposite to the emulator's: replay with one blank field first
        lib.tc_card_destroy(card); card = lib.tc_card_create(GEN); keep = []
        set_inputs(card, e['run'][0], keep)
        blank = [(v, (0, 0, 0, 0), np.array([(768, 0)], dtype=fxs.RUN_DT)) for v in range(20, 305)]
        fxs.play_fields(card, GEN, [blank], None, 0, None)
        if e['sel']: fxs.play_fields(card, GEN, [as_lines(k) for k in e['sel']], None, e['sel'][0], None)
        st = dict(frames=0, prog_ok=0, prev_ok=0)
        for k in e['run']:
            s1 = fxs.play_fields(card, GEN, [as_lines(k)], None, k, O)
            for key in st: st[key] += s1[key]
    lib.tc_card_destroy(card)
    e['alone'] = '%d/%d' % (min(st['prog_ok'], st['prev_ok']), st['frames'])

# (2) the whole window in sequence on one card
allf = sorted(fields)
card = lib.tc_card_create(GEN); keep = []
set_inputs(card, allf[0], keep)
fxs.align_parity(card, GEN, allf[0], O)
frames = ok = 0; per = {}; badlist = {}
owner = {}
for e in effects:
    if e.get('status') == 'ok':
        for k in e['run']: owner[k] = e['cell']
for k in allf:
    st = fxs.play_fields(card, GEN, [as_lines(k)], None, k, O)
    good = min(st['prog_ok'], st['prev_ok']); frames += st['frames']; ok += good
    c = owner.get(k)
    if c:
        p = per.setdefault(c, [0, 0]); p[0] += good; p[1] += st['frames']
        if st['frames'] and good < st['frames']:
            first = next(e for e in effects if e['cell'] == c)['run'][0]
            badlist.setdefault(c, []).append('+%d%s' % (k - first, ('P' if st['prog_ok'] < st['frames'] else '') + ('V' if st['prev_ok'] < st['frames'] else '')))
lib.tc_card_destroy(card)
print('sequence replay of the whole trace window: %d/%d frames exact' % (ok, frames))

# --- report
rows = []
print('%-5s %-18s %-5s %4s %5s %8s %9s %11s  %s' % ('cell', 'name', 'bus', 'sel', 'run', 'bytes', 'alone', 'in sequence', 'status'))
for e in effects:
    p = per.get(e['cell'], [0, 0])
    if e.get('status') == 'ok':
        e['in_sequence'] = '%d/%d' % (p[0], p[1]); e['bad_frames'] = badlist.get(e['cell'], [])
    print('%-5s %-18s %s>%s %4s %5s %8s %9s %11s  %s' % (e['cell'], e['name'][:18], e['main'], e['prev'], len(e.get('sel', [])), len(e.get('run', [])), e.get('bytes', '-'), e.get('alone', '-'), e.get('in_sequence', '-'), e.get('status', '?')))
    if e.get('bad_frames'): print('        mismatching frames (P=Program V=Preview): %s' % ' '.join(e['bad_frames'][:30]))
    if show_bursts and e.get('bursts'): print('        ' + ' | '.join(e['bursts'][:8]))
    rows.append({k: v for k, v in e.items() if k not in ('sel', 'run')})
with open(os.path.join(outdir, 'index-%s.json' % name), 'w') as fj: json.dump(rows, fj, indent=1)
