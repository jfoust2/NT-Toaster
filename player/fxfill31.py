# SPDX-License-Identifier: GPL-3.0-or-later
"""Capture the Toaster 3.1 cells the main queue could not: the ones listed in reports/fx31-hung.txt
(hung before the mouse-button release existed, or skipped as loops), one run per speed, with the
release in place. Usage: fxfill31.py [SPEEDS]   (default M,F,S)"""
import subprocess, sys, os, re
here = os.path.dirname(os.path.abspath(__file__))
speeds = (sys.argv[1] if len(sys.argv) > 1 else 'M,F,S').split(',')
hung = os.path.join(here, 'reports', 'fx31-hung.txt')
cells = {}
for line in open(hung).read().splitlines() if os.path.exists(hung) else []:
    m = re.match(r'(\w\d\d)\s+(\w)\s', line)
    if m: cells.setdefault(m.group(2), set()).add(m.group(1))
done = set()
for f in os.listdir(os.path.join(here, 'scripts', '3.1')):
    m = re.match(r'(\w\d\d)_.*\.(\w)\.fxs$', f)
    if m: done.add((m.group(1), m.group(2)))
for sp in speeds:
    todo = sorted(c for c in cells.get(sp, set()) if (c, sp) not in done)
    by_page = {}
    for c in todo: by_page.setdefault(c[0], []).append(c)
    for page, cs in sorted(by_page.items()):
        print('fill-in %s %s: %s' % (page, sp, ','.join(cs)), flush=True)
        subprocess.run([sys.executable, os.path.join(here, 'fxrun31.py'), page, sp, '--cells', ','.join(cs)])
print('FILL31 DONE')
