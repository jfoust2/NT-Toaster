# SPDX-License-Identifier: GPL-3.0-or-later
"""Batch-capture Toaster 2.0 effects from the oracle: boot Copperline + Switcher 2.0 (original card),
and for every cell of one grid page: reset the buses (Main = input 1, Preview = input 2), select the
cell, read its name, set the speed, AUTO. Everything is traced; times are logged to 1/100 s.

Usage: fxbatch.py PAGE SPEED [--cells A11,A12,...] [--per-cell SECONDS] [--tag NAME] [--buses M,P] [--config TOML] [--project N]
  --project N   load project N (PJLD) before the cells: the party wipes live in 004.PJ.NewTek40
  PAGE  A..F     SPEED  S | M | F
Outputs: C:/claude/toaster/work/traces/fx20-<PAGE>-<SPEED>[-tag].tctr.gz and .log. Log lines:
  CAL <e>                                   calibration: M002 issued at elapsed time e (Program -> input 2)
  FX <cell> <tg0> <tg1> <ta0> <ta1> [sped <-1|0|1>] main <n> prev <n> name <text>
                                            GRID issued/settled, AUTO issued/returned (elapsed seconds)
  ERR <cell> <phase> <rc>
Then run fxsplit.py on the pair."""
import subprocess, sys, os, json, shutil

args = sys.argv[1:]
def opt(name, default=None):
    if name in args:
        i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v
    return default
cells_arg = opt('--cells'); per_cell = float(opt('--per-cell', '0')); tag = opt('--tag')
buses = opt('--buses', '1,2').split(','); config = opt('--config', 'a3000-toaster20-trace.toml'); project = opt('--project')
page, speed = args[0].upper(), args[1].upper()
here = os.path.dirname(os.path.abspath(__file__))
slots = json.load(open(os.path.join(here, 'slots20.json')))
cells = cells_arg.split(',') if cells_arg else [s['cell'] for s in slots if s['cell'][0] == page and s['file']]
speed_cmd = {'S': 'SLOW', 'M': 'MEDM', 'F': 'FAST'}[speed]
if not per_cell: per_cell = {'S': 12.0, 'M': 9.0, 'F': 7.0}[speed]
name = 'fx20-%s-%s%s' % (page, speed, ('-' + tag) if tag else '')
trace = r'C:\claude\toaster\work\traces\%s.tctr.gz' % name
amiga_log = 'Toast:%s.log' % name
host_log = r'C:\claude\toaster\amiga\toaster-dhj\%s.log' % name
out_log = r'C:\claude\toaster\work\traces\%s.log' % name

REXX = r"""/* fxbatch.rexx - generated: walk effect cells from a canonical bus state, log, AUTO */
logname = '@LOG@'
if ~show('L','rexxsupport.library') then call addlib('rexxsupport.library',0,-30,0)
call logline 'START' time('S')
do while show('P','ToasterARexx.port') = 0; call delay(25); end
call addlib('ToasterARexx.port',0)
call delay(500)
@PROJECT@call time('R')
signal on syntax; signal on error
cell = '-'; phase = 'setup'
r = Switcher('M00@MAIN@'); r = Switcher('P00@PREV@')
call delay(100)
tc = time('E'); r = Switcher('M002')
call logline 'CAL' tc
call delay(100)
cells = '@CELLS@'
i = 0
next:
  i = i + 1
  if i > words(cells) then signal fin
  cell = word(cells, i)
  phase = 'reset'; r = Switcher('M00@MAIN@'); r = Switcher('P00@PREV@')
rs2:
  call delay(40)
  phase = 'grid'; tg0 = time('E'); r = Switcher('GRID', cell)
  call delay(60)
  tg1 = time('E')
  name = '?'; mn = '?'; pv = '?'
  phase = 'stat1'; name = Switcher('STAT','TEXT')
st2:
  phase = 'stat2'; mn = Switcher('STAT','MAIN')
st3:
  phase = 'stat3'; pv = Switcher('STAT','PREV')
st4:
  sd = '?'
  phase = 'stat4'; sd = Switcher('STAT','SPED')
st5:
  phase = 'speed'; r = Switcher('@SPEED@')
sp2:
  call logline 'GO' cell
  phase = 'auto'; ta0 = time('E'); r = Switcher('AUTO'); ta1 = time('E')
  call logline 'FX' cell tg0 tg1 ta0 ta1 'sped' sd 'main' mn 'prev' pv 'name' name
  call delay(75)
  signal next
syntax:
error:
  call logline 'ERR' cell phase rc
  signal on syntax; signal on error
  if phase = 'reset' then signal rs2
  if phase = 'stat1' then signal st2
  if phase = 'stat2' then signal st3
  if phase = 'stat3' then signal st4
  if phase = 'stat4' then signal st5
  if phase = 'speed' then signal sp2
  if phase = 'auto' then call delay(75)
  signal next
fin:
  call logline 'END' time('E')
  exit
logline: procedure expose logname
  parse arg s
  if exists(logname) then call open(lg, logname, 'A'); else call open(lg, logname, 'W')
  call writeln(lg, s); call close(lg)
  return
"""
rexx = REXX.replace('@PROJECT@', ("r = Switcher('PJLD', '%s')\ncall logline 'PJLD' r\ncall delay(400)\n" % project) if project else '').replace('@LOG@', amiga_log).replace('@CELLS@', ' '.join(cells)).replace('@SPEED@', speed_cmd).replace('@MAIN@', buses[0]).replace('@PREV@', buses[1])
with open(r'C:\claude\toaster\amiga\sys1994\S\fxbatch.rexx', 'w', newline='\n') as f: f.write(rexx)
try: os.remove(host_log)
except OSError: pass

end = 122 + per_cell * len(cells) + 15
launch = ('assign Effects: Toast:Toaster/Effects\nassign ToasterFonts: Toast:Toaster/ToasterFonts\n'
          'assign AuxLibs: Toast:Toaster/AuxLibs\nexecute s:gotoast\ncd Toast:Toaster\nstack 100000\n'
          'setclock load\nrun >NIL: sys:system/RexxMast\nwait 2\nrun >NIL: rx s:fxbatch.rexx\nswitcher\n')
EXE = os.environ.get('VTEXE', r'C:\claude\toaster\Video-toaster-flyer-main\target\release\copperline.exe')
os.chdir(r'C:\claude\toaster\amiga')
ctl_info = r'C:\claude\toaster\amiga\shots\%s.control.json' % name
try: os.remove(ctl_info)
except OSError: pass
cmd = [EXE, '--config', config, '--noaudio', '--rtc-time', '2026-01-01 00:00:00',
       '--key-after', '60', 'rami', '400', '--press-after', '60.1', 'e', '--type-after', '62', 'newshell\n',
       '--type-after', '68', launch, '--screenshot-after', '%.0f' % end, r'shots\%s-end.png' % name,
       '--control-gui', '127.0.0.1:0', '--control-info', ctl_info]
env = dict(os.environ); env.pop('COPPERLINE_DIAG_TOASTER', None)
env['COPPERLINE_DIAG_TOASTER_TRACE'] = trace
env['COPPERLINE_DIAG_TOASTER_TRACE_FROM'] = '6000'
env['COPPERLINE_DIAG_TOASTER_TRACE_TO'] = str(int(end * 60 + 600))
print('%s: %d cells, run to %.0f s, trace %s' % (name, len(cells), end, trace))
import time, json, socket
def log_lines():
    try: return open(host_log, encoding='latin1').read().splitlines()
    except OSError: return []

def control(method, params=None):
    """One request to the emulator's control port (JSON-RPC over TCP); returns the reply or None."""
    try:
        info = json.load(open(ctl_info))
        host, port = info['listen'].rsplit(':', 1)
        with socket.create_connection((host, int(port)), timeout=5) as c:
            f = c.makefile('rw', encoding='utf-8', newline='\n')
            f.write(json.dumps({'jsonrpc': '2.0', 'id': 1, 'method': 'auth', 'params': {'token': info['token']}}) + '\n'); f.flush()
            f.readline()
            f.write(json.dumps({'jsonrpc': '2.0', 'id': 2, 'method': method, 'params': params or {}}) + '\n'); f.flush()
            return f.readline().strip()
    except Exception as ex:
        return 'control failed: %r' % (ex,)

# Effects that hold until the operator clicks (F34 Old Film) keep AUTO from returning: when a cell's AUTO
# is overdue, hold a mouse button down for 600 ms through the control port (animfxhandler: the loop ends on
# a button seen held in the hardware for a few fields). Such cells are listed as HELD in the log.
RELEASES = [('left button', 'input.mouse', {'left': True}, {'left': False}),
            ('right button', 'input.mouse', {'right': True}, {'right': False}),
            ('left button again', 'input.mouse', {'left': True}, {'left': False})]
hung = None; ended = False; held = {}
with open(r'shots\%s.run.log' % name, 'w') as log:
    proc = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT, env=env)
    end_at = None; go_seen = {}; tries = {}; next_try = {}
    while proc.poll() is None:
        time.sleep(1)
        lines = log_lines(); now = time.time()
        if any(l.startswith('END') for l in lines):
            ended = True
            if end_at is None: end_at = now + 8
            elif now > end_at: proc.terminate(); break
            continue
        done = set(l.split()[1] for l in lines if l.startswith('FX '))
        go = [l.split() for l in lines if l.startswith('GO ')]
        if go:
            cell = go[-1][1]
            if cell not in go_seen: go_seen[cell] = now
            if cell not in done:
                allowed = {'S': 40.0, 'M': 30.0, 'F': 25.0}[speed]
                n = tries.get(cell, 0)
                if now - go_seen[cell] > allowed and now >= next_try.get(cell, 0):
                    if n < len(RELEASES):
                        how, method, params, after = RELEASES[n]
                        r = control(method, params)
                        time.sleep(0.6)
                        control(method, after)
                        print('%s: AUTO overdue after %.0f s, sent %s (%s)' % (cell, now - go_seen[cell], how, (r or '')[:80]), flush=True)
                        tries[cell] = n + 1; next_try[cell] = now + 15; held[cell] = how
                    else:
                        hung = cell; proc.terminate(); break
    try: proc.wait(timeout=30)
    except subprocess.TimeoutExpired: proc.kill()
print('exit', proc.returncode)
lines = log_lines()
if lines:
    shutil.copyfile(host_log, out_log)
    done = [l.split()[1] for l in lines if l.startswith('FX ')]
    heldok = {c: h for c, h in held.items() if c in done}
    if heldok:
        with open(out_log, 'a') as f: f.write('HELD ' + ' '.join('%s:%s' % ch for ch in heldok.items()) + '\n')
    print('log: %d lines, %d FX, %d ERR, last: %s' % (len(lines), len(done), sum(l.startswith('ERR ') for l in lines), lines[-1]))
    print('RESULT name=%s done=%d hung=%s ended=%d held=%s' % (name, len(done), hung or '-', int(ended), ','.join(heldok)))
else:
    print('no ARexx log found')
