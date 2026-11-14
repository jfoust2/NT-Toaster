# SPDX-License-Identifier: GPL-3.0-or-later
"""Batch-capture Toaster 3.1 effects (4000 card) from the oracle: boot Copperline as an A4000 with the
Switcher 3.1, and for every cell of one grid page: reset the buses (Main = input 1, Preview = input 2),
select the cell, read its name and status, set the speed, AUTO, wait for the transition to finish.
Everything is traced; times are logged to 1/100 s.

Usage: fxbatch31.py PAGE SPEED [--cells A11,A12,...] [--per-cell SECONDS] [--tag NAME] [--buses M,P] [--config TOML]
  PAGE  A..I     SPEED  S | M | F | D (leave the effect's default speed)
Outputs: C:/claude/toaster/work/traces/fx31-<PAGE>-<SPEED>[-tag].tctr.gz and .log. Log lines:
  CAL <e>            calibration: M002 issued at elapsed time e (Program -> input 2)
  FX <cell> <trs> <tg0> <tg1> <tmk> <ta0> <ta1> <ta2> grid <rc> tbar <n> sped <n> fcnt <n> main <n> prev <n> name <text>
                     reset issued, GRID issued/settled, marker issued (Preview to a spare input and back),
                     AUTO issued/returned, end of the wait for the effect's frame count
  FIN <trs> <tmk>    a last reset and marker, so the last effect has an end
  ERR <cell> <phase> <rc>
Then run fxsplit31.py on the pair."""
import subprocess, sys, os, shutil

args = sys.argv[1:]
def opt(name, default=None):
    if name in args:
        i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v
    return default
cells_arg = opt('--cells'); per_cell = float(opt('--per-cell', '0')); tag = opt('--tag')
buses = opt('--buses', '1,2').split(','); config = opt('--config', 'a4000-toaster31-trace.toml')
page, speed = args[0].upper(), args[1].upper()
cells = cells_arg.split(',') if cells_arg else ['%s%d%d' % (page, r, c) for r in range(1, 5) for c in range(1, 9)]
speed_cmd = {'S': 'SLOW', 'M': 'MEDM', 'F': 'FAST', 'D': 'NOPR'}[speed]
mark = next(n for n in '3412' if n not in buses)      # the marker input: one that is on neither bus
if not per_cell: per_cell = {'S': 34.0, 'M': 28.0, 'F': 24.0, 'D': 28.0}[speed]   # an allowance: the run stops itself when the script logs END
name = 'fx31-%s-%s%s' % (page, speed, ('-' + tag) if tag else '')
trace = r'C:\claude\toaster\work\traces\%s.tctr.gz' % name
amiga_log = 'Aux:%s.log' % name
host_log = r'C:\claude\toaster\amiga\vt30aux\%s.log' % name
out_log = r'C:\claude\toaster\work\traces\%s.log' % name
rexx_name = 'fxbatch31-%s.rexx' % name

REXX = r"""/* fxbatch31.rexx - generated: walk Toaster 3.1 effect cells from a canonical bus state, log, AUTO */
logname = '@LOG@'
if ~show('L','rexxsupport.library') then call addlib('rexxsupport.library',0,-30,0)
call logline 'START' time('S')
do while show('P','ToasterARexx.port') = 0; call delay(25); end
call addlib('ToasterARexx.port',0)
call delay(500)
call time('R')
signal on syntax; signal on error
cell = '-'; phase = 'setup'
r = Switcher('M00@MAIN@'); r = Switcher('P00@PREV@')
call delay(150)
tc = time('E'); r = Switcher('M002')
call logline 'CAL' tc
call delay(150)
cells = '@CELLS@'
i = 0
next:
  i = i + 1
  if i > words(cells) then signal fin
  cell = word(cells, i)
  phase = 'reset'; trs = time('E'); r = Switcher('M00@MAIN@'); r = Switcher('P00@PREV@')
rs2:
  call delay(60)
  rg = '?'
  phase = 'grid'; tg0 = time('E'); rg = Switcher('GRID', cell)
gr2:
  call delay(100)
  tg1 = time('E')
  name = '?'; mn = '?'; pv = '?'; sd = '?'; fc = '?'; tb = '?'
  phase = 'stat1'; name = Switcher('STAT','FXNM')
st2:
  phase = 'stat2'; mn = Switcher('STAT','MAIN')
st3:
  phase = 'stat3'; pv = Switcher('STAT','PREV')
st4:
  phase = 'stat4'; sd = Switcher('STAT','SPED')
st5:
  phase = 'speed'; r = Switcher('@SPEED@')
sp2:
  call delay(40)
  phase = 'stat5'; fc = Switcher('STAT','FCNT')
st6:
  call logline 'GO' cell fc
  /* the marker: Preview to input @MARK@ and back, visible in the trace just before AUTO */
  phase = 'mark'; tmk = time('E'); r = Switcher('P00@MARK@')
mk2:
  call delay(10)
  phase = 'mark2'; r = Switcher('P00@PREV@')
mk3:
  call delay(50)
  phase = 'auto'; ta0 = time('E'); r = Switcher('AUTO'); ta1 = time('E')
au2:
  /* AUTO returns before the effect is over: wait its frame count out */
  w = 400
  if datatype(fc,'W') then if fc > 0 & fc < 2000 then w = trunc(fc * 50 / 30) + 125
  call delay(w)
  phase = 'tbar'; tb = Switcher('STAT','TBAR')
tb2:
  ta2 = time('E')
  call logline 'FX' cell trs tg0 tg1 tmk ta0 ta1 ta2 'grid' rg 'tbar' tb 'sped' sd 'fcnt' fc 'main' mn 'prev' pv 'name' name
  signal next
syntax:
error:
  call logline 'ERR' cell phase rc
  signal on syntax; signal on error
  if phase = 'reset' then signal rs2
  if phase = 'grid' then signal gr2
  if phase = 'stat1' then signal st2
  if phase = 'stat2' then signal st3
  if phase = 'stat3' then signal st4
  if phase = 'stat4' then signal st5
  if phase = 'speed' then signal sp2
  if phase = 'stat5' then signal st6
  if phase = 'mark' then signal mk2
  if phase = 'mark2' then signal mk3
  if phase = 'auto' then do; ta1 = time('E'); signal au2; end
  if phase = 'tbar' then signal tb2
  if phase = 'fin' then signal fin2
  signal next
fin:
  /* one more reset and marker, so the last effect has an end */
  phase = 'fin'
  trs = time('E'); r = Switcher('M00@MAIN@'); r = Switcher('P00@PREV@')
  call delay(60)
  tmk = time('E'); r = Switcher('P00@MARK@')
  call delay(10)
  r = Switcher('P00@PREV@')
  call logline 'FIN' trs tmk
fin2:
  call logline 'END' time('E')
  exit
logline: procedure expose logname
  parse arg s
  if exists(logname) then call open(lg, logname, 'A'); else call open(lg, logname, 'W')
  call writeln(lg, s); call close(lg)
  return
"""
rexx = REXX.replace('@LOG@', amiga_log).replace('@CELLS@', ' '.join(cells)).replace('@SPEED@', speed_cmd).replace('@MAIN@', buses[0]).replace('@PREV@', buses[1]).replace('@MARK@', mark)
with open(os.path.join(r'C:\claude\toaster\amiga\vt30aux', rexx_name), 'w', newline='\n') as f: f.write(rexx)
try: os.remove(host_log)
except OSError: pass

end = 130 + per_cell * len(cells) + 20
launch = ('assign Toaster: VT3:Toaster\nassign Effects: VT3:Toaster/effects\n'
          'assign ToasterFonts: VT3:Toaster/ToasterFonts\nassign AuxLibs: VT3:Toaster/AuxLibs\n'
          'assign vt35: VT3:Toaster add\n'
          'assign LIBS: VT3:SystemStuff/libs ADD\nassign FONTS: VT3:SystemStuff/Fonts ADD\n'
          'cd VT3:Toaster\nstack 100000\n'
          'run >NIL: sys:system/RexxMast\nwait 2\nrun >NIL: sys:rexxc/rx Aux:%s\nVideoToaster\n' % rexx_name)
ctl_info = r'C:\claude\toaster\amiga\shots\%s.control.json' % name
try: os.remove(ctl_info)
except OSError: pass
EXE = os.environ.get('VTEXE', r'C:\claude\toaster\Video-toaster-flyer-main\target\release\copperline.exe')
os.chdir(r'C:\claude\toaster\amiga')
cmd = [EXE, '--config', config, '--noaudio', '--rtc-time', '2026-01-01 00:00:00',
       '--key-after', '45', 'rami', '400', '--press-after', '45.1', 'e', '--type-after', '47', 'newshell\n',
       '--type-after', '53', launch, '--screenshot-after', '%.0f' % end, r'shots\%s-end.png' % name,
       '--control-gui', '127.0.0.1:0', '--control-info', ctl_info]
env = dict(os.environ); env.pop('COPPERLINE_DIAG_TOASTER', None)
env['COPPERLINE_DIAG_TOASTER_TRACE'] = trace
env['COPPERLINE_DIAG_TOASTER_TRACE_FROM'] = '5400'
env['COPPERLINE_DBG_RR_BUDGET_MB'] = '16'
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

# Watch the ARexx log while the emulator runs.
#  - Some 3.1 effects come on and stay (frames, borders, loops) until the operator triggers them again; AUTO
#    does not return meanwhile. When a cell's AUTO is overdue, press the space bar (AUTO) through the control
#    port to let it go, so the whole effect, on, hold and off, is in the trace. Such cells are listed as HELD.
#  - If that does not help either, stop the run (the cells after the stuck one are left for another run).
#  - When the script logs END, stop a few seconds later instead of sitting out the time allowance.
# The Switcher's looping/holding anim effects end only when a mouse button is seen held down in the
# hardware for a few fields (animfxhandler.a: IsLMBup / IsRMBup on every field); keys and ARexx are not
# read while they play. So: left button down, hold it 600 ms, release. The right button as a second try.
RELEASES = [('left button', 'input.mouse', {'left': True}, {'left': False}),
            ('right button', 'input.mouse', {'right': True}, {'right': False}),
            ('left button again', 'input.mouse', {'left': True}, {'left': False})]
hung = None; ended = False; held = {}
with open(r'shots\%s.run.log' % name, 'w') as log:
    proc = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT, env=env)
    seen = 0; last_change = None; end_at = None; go_seen = {}; tries = {}; next_try = {}
    while proc.poll() is None:
        time.sleep(1)
        lines = log_lines(); now = time.time()
        if len(lines) != seen:
            seen = len(lines); last_change = now
        if any(l.startswith('END') for l in lines):
            ended = True
            if end_at is None: end_at = now + 6
            elif now > end_at: proc.terminate(); break
            continue
        done = set(l.split()[1] for l in lines if l.startswith('FX '))
        go = [l.split() for l in lines if l.startswith('GO ')]
        if go:
            cell = go[-1][1]
            if cell not in go_seen: go_seen[cell] = now
            if cell not in done:
                try: fc = float(go[-1][2])
                except (IndexError, ValueError): fc = 300.0
                if not 0 < fc < 2000: fc = 300.0
                allowed = 1.5 * fc / 30.0 + 20.0                      # real seconds; the emulator runs at least that fast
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
        elif last_change is not None and any(l.startswith('CAL') for l in lines) and now - last_change > 120:
            rest = [c for c in cells if c not in done]
            hung = rest[0] if rest else '?'
            proc.terminate(); break
    try: proc.wait(timeout=30)
    except subprocess.TimeoutExpired: proc.kill()
print('exit', proc.returncode)
lines = log_lines()
if lines:
    shutil.copyfile(host_log, out_log)
    done = [l.split()[1] for l in lines if l.startswith('FX ')]
    heldok = {c: h for c, h in held.items() if c in done}          # cells that went on after a key press
    if heldok:
        with open(out_log, 'a') as f: f.write('HELD ' + ' '.join('%s:%s' % ch for ch in heldok.items()) + '\n')
    print('log: %d lines, %d FX, %d ERR, last: %s' % (len(lines), len(done), sum(l.startswith('ERR ') for l in lines), lines[-1]))
    rest = [c for c in cells if c not in done and c != hung]
    print('RESULT name=%s done=%d hung=%s ended=%d rest=%s held=%s' % (name, len(done), hung or '-', int(ended), ','.join(rest) if (hung or not ended) else '', ','.join(heldok)))
else:
    print('no ARexx log found')
    print('RESULT name=%s done=0 hung=- ended=0 rest=%s' % (name, ','.join(cells)))
