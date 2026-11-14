# SPDX-License-Identifier: GPL-3.0-or-later
"""Split a Toaster 3.1 batch trace (fxbatch31.py, 4000 card) into one FXS3 field script per effect,
verifying by playback through libtoastercard while the trace streams by.

Usage: fxsplit31.py NAME [--out DIR] [--inputs DIR] [--no-trim] [--mark N]
  NAME = fx31-<PAGE>-<SPEED>[-tag]; reads C:/claude/toaster/work/traces/NAME.tctr.gz and NAME.log.

Alignment. The Amiga clock loses time while a 3.1 effect runs, so log times cannot be mapped to
fields globally. Instead the capture script puts a marker in the trace before every AUTO: Preview
goes to input 3 and back (the card's PV mux = 2 for a few fields). The k-th marker in the trace is
the k-th FX line of the log; around it the Switcher is idle and the clock is good, so
    AUTO field  = marker field + (ta0 - tmk) * 59.94
    reset field = marker field - (tmk - trs) * 59.94      (the bus reset that starts the cell)
An effect's window runs from 3 fields before its AUTO to 4 before the next cell's reset (the capture
script waits for the effect's frame count before going on). The script is that window trimmed to the
fields where the header words are changing (the Switcher's start latency and the wait are dropped).
The first cell's bus reset is saved as _cut.fxs: what the Switcher sends for a plain cut and while
idle; the shell uses it for TAKE and idling.

Checks: (1) the whole trace in sequence on one card against the emulator's output CRCs, attributed to
effects; (2) each written script alone through the C loader/player (after the cut script, fresh card)."""
import sys, os, gzip, json, re, struct, zlib, ctypes, collections
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fxs3

args = sys.argv[1:]
def opt(name, default=None):
    if name in args:
        i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v
    return default
outdir = opt('--out', r'C:\claude\toaster\NT-Toaster\player\scripts\3.1')
indir = opt('--inputs', r'C:\claude\toaster\work\traces\in20')
MARK = int(opt('--mark', '3')) - 1                      # the marker's PV mux value
trim = '--no-trim' not in args
if not trim: args.remove('--no-trim')
name = args[0]
trace = r'C:\claude\toaster\work\traces\%s.tctr.gz' % name
log = r'C:\claude\toaster\work\traces\%s.log' % name
speed = name.split('-')[2]
GEN = 1
FPS = 59.94
LEAD, TAIL = 2, 12

# --- the ARexx log
effects = []; fin = None; held = {}
pat = re.compile(r'FX\s+(\S+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+grid\s*(.*?)\s*tbar\s*(.*?)\s*sped\s*(.*?)\s*fcnt\s*(.*?)\s*main\s*(.*?)\s*prev\s*(.*?)\s*name ?(.*)')
for line in open(log, encoding='latin1').read().splitlines():
    m = pat.match(line)
    if m:
        g = m.groups()
        effects.append(dict(cell=g[0], trs=float(g[1]), tg0=float(g[2]), tg1=float(g[3]), tmk=float(g[4]), ta0=float(g[5]), ta1=float(g[6]), ta2=float(g[7]),
                            grid=g[8], tbar=g[9], sped=g[10], fcnt=g[11], main=g[12], prev=g[13], name=g[14].strip()))
    m = re.match(r'FIN\s+([\d.]+)\s+([\d.]+)', line)
    if m: fin = dict(trs=float(m.group(1)), tmk=float(m.group(2)))
    if line.startswith('HELD '):                         # cells the capture had to release with a mouse button: they hold
        for item in line.split()[1:]: held[item.split(':')[0]] = item.split(':', 1)[-1]
print('%d effects in the log%s' % (len(effects), '' if fin else ' (no FIN line: the last effect has no end marker)'))
if not effects: sys.exit(1)
cells = effects + ([fin] if fin else [])               # one marker each, in order

def bus_input(v):
    """STAT MAIN/PREV report a bit mask: 1, 2, 4, 8 = inputs 1..4."""
    try: n = int(v)
    except ValueError: return 0
    return {1: 1, 2: 2, 4: 3, 8: 4}.get(n, 0)
def default_speed(v):
    """STAT SPED: lowest two bits M=00 F=01 V=10 S=11 -> -1 slow, 0 medium, 1 fast."""
    try: n = int(v)
    except ValueError: return None
    return {0: 0, 1: 1, 2: 0, 3: -1}[n & 3]
def safe(s): return re.sub(r'[^A-Za-z0-9_.+-]+', '_', s).strip('_') or 'unnamed'

# --- the card that replays everything in sequence
lib = fxs3.card_lib()
lib.tc_card_regs.argtypes = [ctypes.c_void_p]; lib.tc_card_regs.restype = ctypes.c_void_p
for fn in ('tc_am', 'tc_pv'):
    getattr(lib, fn).argtypes = [ctypes.c_void_p]; getattr(lib, fn).restype = ctypes.c_int
keep = {}
def load_inputs(card, store):
    from PIL import Image
    for n in range(4):
        p = os.path.join(indir, 'input%d.png' % (n + 1))
        if os.path.exists(p):
            a = np.asarray(Image.open(p).convert('RGB').resize((752, 480))).astype(np.uint32)
            pic = np.ascontiguousarray(a[:, :, 0] | (a[:, :, 1] << 8) | (a[:, :, 2] << 16) | 0xFF000000)
            store[n] = pic; lib.tc_card_set_input(card, n, pic.ctypes.data)
card = lib.tc_card_create(GEN); load_inputs(card, keep)
blank = np.full(768, 0xFF606060, dtype=np.uint32)
def blank_field(c):
    for vpos in range(20, 305): lib.tc_card_line(c, vpos, fxs3.HEADER(0, 0, 0, 0), blank.ctypes.data)
    lib.tc_card_end_field(c)

os.makedirs(outdir, exist_ok=True)
ROLL = 420
roll = collections.OrderedDict()   # the last ROLL fields: field -> dict(packed, hh, O, good)
intern = {}                        # identical line run strings share one object
st = dict(first=True, phased=False, pv=None, frames=0, ok=0, nfields=0, first_field=None, last_field=None, markers=0, cut_done=False)
open_w = None                      # the effect window being collected: dict(e, a0, fields {field: rec})

def changed(recs, ks):
    """Fields whose header words differ from those two fields earlier."""
    return [k for k in ks if (k - 2) in recs and recs[k]['hh'] != recs[k - 2]['hh']]

def alone_check(path, recs, lo, with_cut=True):
    """Play the written script through the C loader/player on a fresh card (after the cut script)."""
    fx = lib.tc_fx_load_file(path.encode('mbcs'))
    if not fx: return 'C loader rejects it'
    n = lib.tc_fx_fields(fx); best = (0, 0)
    cutp = os.path.join(outdir, '_cut.fxs'); cut = lib.tc_fx_load_file(cutp.encode('mbcs')) if with_cut and os.path.exists(cutp) else None
    for phase in (0, 1):
        c = lib.tc_card_create(GEN); s2 = {}; load_inputs(c, s2)
        if cut:
            for k in range(lib.tc_fx_fields(cut)): lib.tc_fx_play_field(cut, k, c, 0, 0)
        if phase: blank_field(c)
        fr = ok = 0
        for k in range(n):
            done = lib.tc_fx_play_field(fx, k, c, 0, 0)
            O = recs[lo + k]['O'] if (lo + k) in recs else None
            if done == 1 and O:
                fr += 1
                ok += fxs3.crc_pic(lib.tc_card_program(c)) == O[0] and fxs3.crc_pic(lib.tc_card_preview(c)) == O[1]
        lib.tc_card_destroy(c)
        if (ok, fr) > best: best = (ok, fr)
    lib.tc_fx_free(fx)
    if cut: lib.tc_fx_free(cut)
    return '%d/%d' % best

def write_cut(reset_est):
    ks = [k for k in roll if k >= reset_est - 6]
    ch = [k for k in changed(roll, ks) if k <= reset_est + 40]
    if not ch: print('cut: no header change near the first reset (field %d)' % reset_est); return
    lo = ch[0] - 1; hi = lo + 47
    if hi not in roll: print('cut: the reset is too far back'); return
    meta = dict(name='cut', cell='', speed='', main=str(bus_input(effects[0]['main']) or 1), prev=str(bus_input(effects[0]['prev']) or 2), source=name, t0=lo, select_fields=0, fields=hi - lo + 1, system='Toaster 3.1, 4000 card')
    path = os.path.join(outdir, '_cut.fxs')
    size = fxs3.write_script(path, GEN, meta, [roll[k]['packed'] for k in range(lo, hi + 1)])
    good = [roll[k]['good'] for k in range(lo, hi + 1) if roll[k]['good'] is not None]
    print('cut script: fields %d..%d (reset estimated at %d), %d bytes, in sequence %d/%d, alone %s' % (lo, hi, reset_est, size, sum(good), len(good), alone_check(path, roll, lo, False)), flush=True)

def find_hold(recs):
    """A holding effect: the longest stretch where the fields repeat with some period P (at least 3 periods and
    90 fields). Returns (start, period, end): fields [start, start+P) repeat; the off part begins at `end`."""
    H = [zlib.crc32(b''.join(struct.pack('<H4H', v, *h) + rb for v, h, nr, rb in r['packed'])) for r in recs]
    N = len(H); best = None
    for P in range(1, min(600, N // 3) + 1):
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

def close_window(w, a1):
    e = w['e']; recs = w['fields']
    ks = [k for k in sorted(recs) if w['a0'] <= k <= a1]
    good = [recs[k]['good'] for k in ks if recs[k]['good'] is not None]
    e['in_sequence'] = '%d/%d' % (sum(good), len(good))
    e['bad_frames'] = ['+%d' % (k - w['a0']) for k in ks if recs[k]['good'] is False][:40]
    ch = changed(recs, ks)
    if not ks or not ch:
        e['status'] = 'no activity'; return
    lo, hi = ks[0], ks[-1]
    if trim: lo = max(lo, ch[0] - LEAD); hi = min(hi, ch[-1] + TAIL)
    e['lead_trim'] = lo - ks[0]; e['tail_trim'] = ks[-1] - hi; e['window'] = [ks[0], ks[-1]]
    meta = dict(name=e['name'], cell=e['cell'], speed=speed, main=str(bus_input(e['main']) or 1), prev=str(bus_input(e['prev']) or 2), source=name, t0=lo,
                select_fields=0, fields=hi - lo + 1, system='Toaster 3.1, 4000 card', sped=e['sped'], fcnt=e['fcnt'])
    if e['cell'] in held:
        h = find_hold([recs[k] for k in range(lo, hi + 1)])
        if h: meta['hold_start'], meta['hold_period'], meta['hold_end'] = h; meta['held_by'] = held[e['cell']]; e['hold'] = h
        else: e['hold'] = 'no repeating hold found'
    ds = default_speed(e['sped'])
    if ds is not None: meta['default_speed'] = ds
    e['path'] = os.path.join(outdir, '%s_%s.%s.fxs' % (e['cell'], safe(e['name']), speed))
    e['bytes'] = fxs3.write_script(e['path'], GEN, meta, [recs[k]['packed'] for k in range(lo, hi + 1)])
    e['fields'] = hi - lo + 1
    tg = [recs[k]['good'] for k in range(lo, hi + 1) if recs[k]['good'] is not None]
    e['in_script'] = '%d/%d' % (sum(tg), len(tg))
    e['alone'] = alone_check(e['path'], recs, lo)
    e['status'] = 'ok'
    print('%-4s %-22s %4d fields (window %d, lead -%d, tail -%d) %8d bytes  in sequence %-9s alone %s%s' % (e['cell'], e['name'][:22], e['fields'], len(ks), e['lead_trim'], e['tail_trim'], e['bytes'], e['in_script'], e['alone'],
          ('  hold %s' % (e['hold'],)) if 'hold' in e else ''), flush=True)

def on_marker(field):
    """The j-th marker: closes the previous effect's window and opens this cell's."""
    global open_w
    j = st['markers']; st['markers'] += 1
    if j >= len(cells):
        # a marker with no log line: the cell whose AUTO never returned (a looping effect). It still ends the effect before it.
        if open_w is not None:
            c = cells[-1]
            close_window(open_w, int(round(field - (c['tmk'] - c['trs']) * FPS)) - 4); open_w = None
        print('marker at field %d has no log line (the run stopped in that cell)' % field); return
    c = cells[j]
    reset_est = int(round(field - (c['tmk'] - c['trs']) * FPS))
    if j == 0: st['m0'] = (field, c['tmk'])
    drift = field - (st['m0'][0] + (c['tmk'] - st['m0'][1]) * FPS)
    if open_w is not None:
        close_window(open_w, reset_est - 4); open_w = None
    if not st['cut_done']:
        write_cut(reset_est); st['cut_done'] = True
    if j < len(effects):
        e = effects[j]; e['marker'] = field; e['drift'] = int(round(drift))
        a0 = int(round(field + (e['ta0'] - e['tmk']) * FPS)) - 3
        open_w = dict(e=e, a0=a0, fields={})
        for k in roll:                                   # the two fields before the window, for the change test
            if k >= a0 - 2: open_w['fields'][k] = roll[k]

def finish_field(field, lines, O, Is):
    for nn, pic in Is:
        keep[nn & 3] = pic; lib.tc_card_set_input(card, nn & 3, pic.ctypes.data)
    if st['first']:
        st['first'] = False; st['first_field'] = field
    if O is not None and not st['phased']:
        st['phased'] = True                             # the first frame the emulator composed: match our frame phase to it
        if st['nfields'] % 2 == 0: blank_field(card)
    packed = []
    for vpos, h, px in lines:
        nr, rb = fxs3.rle_pixels(px)
        rb = intern.setdefault(rb, rb)
        packed.append((vpos, h, nr, rb))
        lib.tc_card_line(card, vpos, fxs3.HEADER(*h), np.ascontiguousarray(px).ctypes.data)
    done = lib.tc_card_end_field(card)
    st['nfields'] += 1; st['last_field'] = field
    good = None
    if done == 1 and O is not None:
        good = bool(fxs3.crc_pic(lib.tc_card_program(card)) == O[0] and fxs3.crc_pic(lib.tc_card_preview(card)) == O[1])
        st['frames'] += 1; st['ok'] += good
    rec = dict(packed=packed, hh=zlib.crc32(b''.join(struct.pack('<4H', *h) for _, h, _ in lines)), O=O, good=good)
    roll[field] = rec
    while len(roll) > ROLL: roll.popitem(last=False)
    if open_w is not None and field >= open_w['a0'] - 2: open_w['fields'][field] = rec
    rg = lib.tc_card_regs(card); pv = lib.tc_pv(rg)
    # a marker is a short pulse: Preview goes to the marker input and comes back to where it was
    if pv == MARK and st['pv'] is not None and st['pv'] != MARK:
        st['mk_start'] = field; st['mk_before'] = st['pv']
    elif pv != MARK and st['pv'] == MARK and st.get('mk_start') is not None:
        if field - st['mk_start'] <= 60 and pv == st['mk_before']: on_marker(st['mk_start'])
        st['mk_start'] = None
    st['pv'] = pv
    if len(intern) > 200000: intern.clear()

# --- stream the trace
head2 = open(trace, 'rb').read(2)
f = gzip.open(trace, 'rb') if head2 == bytes([0x1f, 0x8b]) else open(trace, 'rb')
assert f.read(9)[:4] == b'TCTR'
cur = None; lines = []; O = None; Is = []
truncated = False
try:
    while True:
        tag = f.read(1)
        if not tag: break
        if tag == b'L':
            hdr = f.read(16)
            if len(hdr) < 16: break
            field, vpos, r, g, b, i, n = struct.unpack('<IHHHHHH', hdr)
            raw = f.read(n * 4)
            if len(raw) < n * 4: break
            if field != cur:
                if cur is not None: finish_field(cur, lines, O, Is)
                cur = field; lines = []; O = None; Is = []
            lines.append((vpos, (r, g, b, i), np.frombuffer(raw, dtype=np.uint32)))
        elif tag == b'E': f.read(13)
        elif tag == b'I':
            field, nn, cnt = struct.unpack('<IBI', f.read(9)); pic = f.read(cnt * 4)
            if cnt == 752 * 480: Is.append((nn, np.frombuffer(pic, dtype=np.uint32).copy()))
        elif tag == b'O':
            vals = struct.unpack('<I6I', f.read(28)); O = vals[1:]
except (EOFError, struct.error, zlib.error, OSError) as ex:
    truncated = True                                      # the emulator was stopped: the gzip stream has no end marker
    print('trace ends abruptly (%s): the run was stopped; the last partial field is dropped' % type(ex).__name__)
try: f.close()
except Exception: pass
if cur is not None and lines and not truncated: finish_field(cur, lines, O, Is)
if open_w is not None:                                   # no end marker: take what there is
    close_window(open_w, st['last_field']); open_w = None
lib.tc_card_destroy(card)
print('trace: fields %s..%s (%d), %d markers for %d cells; sequence replay of the whole trace: %d/%d frames exact'
      % (st['first_field'], st['last_field'], st['nfields'], st['markers'], len(cells), st['ok'], st['frames']))

rows = []
for e in effects:
    if 'status' not in e: e['status'] = 'not reached'
    if e['status'] != 'ok': print('%-4s %-22s %s  (in sequence %s)' % (e['cell'], e['name'][:22], e['status'], e.get('in_sequence', '-')))
    rows.append({k: v for k, v in e.items()})
print('clock drift at the markers (fields): ' + ' '.join(str(e.get('drift', '?')) for e in effects))
with open(os.path.join(outdir, 'index-%s.json' % name), 'w') as fj: json.dump(rows, fj, indent=1)
