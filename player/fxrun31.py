# SPDX-License-Identifier: GPL-3.0-or-later
"""Capture and split one Toaster 3.1 grid page at one speed, getting past cells that hang.

Usage: fxrun31.py PAGE SPEED [--cells A11,...] [--skip-loops]
Runs fxbatch31.py; if the run stopped in a cell whose AUTO never returned (a looping effect), notes the
cell in reports/fx31-hung.txt and runs again for the cells after it (tags p2, p3, ...). Every part's
trace is split with fxsplit31.py; reports go to reports/<name>.txt.
--skip-loops leaves out cells whose label says "Loop" (from shell/grid31.dat) without trying them."""
import subprocess, sys, os, re, struct
here = os.path.dirname(os.path.abspath(__file__))
args = sys.argv[1:]
def opt(name, default=None):
    if name in args:
        i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v
    return default
cells_arg = opt('--cells'); skip_loops = '--skip-loops' in args
if skip_loops: args.remove('--skip-loops')
page, speed = args[0].upper(), args[1].upper()

labels = {}
gp = os.path.join(here, '..', 'shell', 'grid31.dat')
if os.path.exists(gp):
    d = open(gp, 'rb').read(); n = struct.unpack_from('<H', d, 4)[0]; pos = 6
    for k in range(n):
        labels[d[pos:pos + 4].rstrip(b'\0').decode()] = d[pos + 4:pos + 28].rstrip(b'\0').decode('latin1'); pos += 53 + 11520
cells = cells_arg.split(',') if cells_arg else ['%s%d%d' % (page, r, c) for r in range(1, 5) for c in range(1, 9)]
if labels: cells = [c for c in cells if labels.get(c)]                      # empty buttons are not worth a visit
hungfile = os.path.join(here, 'reports', 'fx31-hung.txt')
os.makedirs(os.path.join(here, 'reports'), exist_ok=True)
if skip_loops:
    loops = [c for c in cells if 'loop' in labels.get(c, '').lower()]
    cells = [c for c in cells if c not in loops]
    for c in loops:
        with open(hungfile, 'a') as f: f.write('%s %s %s skipped (loop)\n' % (c, speed, labels.get(c, '')))

part = 1
while cells and part <= 8:
    tag = [] if part == 1 else ['--tag', 'p%d' % part]
    r = subprocess.run([sys.executable, os.path.join(here, 'fxbatch31.py'), page, speed, '--cells', ','.join(cells)] + tag, capture_output=True, text=True)
    out = r.stdout.strip().splitlines()
    res = next((l for l in reversed(out) if l.startswith('RESULT ')), None)
    print('\n'.join(l[:160] for l in out[-3:]), flush=True)
    if not res: print('no result line; stopping'); break
    m = re.match(r'RESULT name=(\S+) done=(\d+) hung=(\S+) ended=(\d) rest=(\S*)', res)
    name, done, hung, ended, rest = m.group(1), int(m.group(2)), m.group(3), int(m.group(4)), m.group(5)
    if done:
        rep = os.path.join(here, 'reports', name + '.txt')
        with open(rep, 'w') as f:
            subprocess.run([sys.executable, os.path.join(here, 'fxsplit31.py'), name], stdout=f, stderr=subprocess.STDOUT)
        tail = open(rep).read().strip().splitlines()[-3:]
        print('\n'.join(l[:200] for l in tail), flush=True)
    if hung != '-':
        with open(hungfile, 'a') as f: f.write('%s %s %s hung (AUTO never returned)\n' % (hung, speed, labels.get(hung, '')))
        print('hung in %s %s' % (hung, labels.get(hung, '')), flush=True)
    new = [c for c in rest.split(',') if c]
    if not new or (not done and hung == '-' and new == cells): break       # finished, or nothing is moving
    cells = new; part += 1
print('PAGE %s %s DONE' % (page, speed), flush=True)
