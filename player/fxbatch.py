"""Batch-capture Toaster 2.0 effects from the oracle: boot Copperline + Switcher 2.0 (original card),
and for every cell of one grid page: reset the buses (Main = input 1, Preview = input 2), select the
cell, read its name, set the speed, AUTO. Everything is traced; times are logged to 1/100 s.

Usage: fxbatch.py PAGE SPEED [--cells A11,A12,...] [--per-cell SECONDS] [--tag NAME] [--buses M,P] [--config TOML]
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
buses = opt('--buses', '1,2').split(','); config = opt('--config', 'a3000-toaster20-trace.toml')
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
call time('R')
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
rexx = REXX.replace('@LOG@', amiga_log).replace('@CELLS@', ' '.join(cells)).replace('@SPEED@', speed_cmd).replace('@MAIN@', buses[0]).replace('@PREV@', buses[1])
with open(r'C:\claude\toaster\amiga\sys1994\S\fxbatch.rexx', 'w', newline='\n') as f: f.write(rexx)
try: os.remove(host_log)
except OSError: pass

end = 122 + per_cell * len(cells) + 15
launch = ('assign Effects: Toast:Toaster/Effects\nassign ToasterFonts: Toast:Toaster/ToasterFonts\n'
          'assign AuxLibs: Toast:Toaster/AuxLibs\nexecute s:gotoast\ncd Toast:Toaster\nstack 100000\n'
          'setclock load\nrun >NIL: sys:system/RexxMast\nwait 2\nrun >NIL: rx s:fxbatch.rexx\nswitcher\n')
EXE = os.environ.get('VTEXE', r'C:\claude\toaster\Video-toaster-flyer-main\target\release\copperline.exe')
os.chdir(r'C:\claude\toaster\amiga')
cmd = [EXE, '--config', config, '--noaudio', '--rtc-time', '2026-01-01 00:00:00',
       '--key-after', '60', 'rami', '400', '--press-after', '60.1', 'e', '--type-after', '62', 'newshell\n',
       '--type-after', '68', launch, '--screenshot-after', '%.0f' % end, r'shots\%s-end.png' % name]
env = dict(os.environ); env.pop('COPPERLINE_DIAG_TOASTER', None)
env['COPPERLINE_DIAG_TOASTER_TRACE'] = trace
env['COPPERLINE_DIAG_TOASTER_TRACE_FROM'] = '6000'
env['COPPERLINE_DIAG_TOASTER_TRACE_TO'] = str(int(end * 60 + 600))
print('%s: %d cells, run to %.0f s, trace %s' % (name, len(cells), end, trace))
with open(r'shots\%s.run.log' % name, 'w') as log:
    r = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, env=env)
print('exit', r.returncode)
if os.path.exists(host_log):
    shutil.copyfile(host_log, out_log)
    lines = open(out_log).read().splitlines()
    print('log: %d lines, %d FX, %d ERR, last: %s' % (len(lines), sum(l.startswith('FX ') for l in lines), sum(l.startswith('ERR ') for l in lines), lines[-1] if lines else ''))
else:
    print('no ARexx log found')
