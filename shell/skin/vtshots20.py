# SPDX-License-Identifier: GPL-3.0-or-later
"""Native-resolution pictures of the Toaster 2.0 Switcher panel in several states, for the NT-Toaster skin.

Boots the emulated A3000 with the 2.0 Switcher (config a3000-toaster20-trace.toml), drives it by ARexx
(a generated script that changes buses, speed and grid page at fixed emulated seconds) and takes
`capture.screenshot {"native": true}` through the emulator's control port at the right moments. The
pointer is driven off the screen first with plain mouse deltas (input.mouse_to does not move the Toaster's).
Output: C:/claude/toaster/NT-Toaster/shell/skin/shots/panel20-<state>.png"""
import subprocess, os, sys, json, socket, time
AMIGA = r'C:\claude\toaster\amiga'
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'shots')
os.makedirs(OUT, exist_ok=True)
EXE = os.environ.get('VTEXE', r'C:\claude\toaster\Video-toaster-flyer-main\target\release\copperline.exe')
ctl_info = os.path.join(OUT, 'control20.json')
try: os.remove(ctl_info)
except OSError: pass

# states: (emulated second, ARexx calls, screenshot name)   -- the Switcher is up at about 95 s
STATES = [
    (112, ["Switcher('M001')", "Switcher('P002')", "Switcher('MEDM')"], 'base'),
    (118, ["Switcher('GRID','B11')"], 'B'),
    (124, ["Switcher('GRID','C11')"], 'C'),
    (130, ["Switcher('GRID','D11')"], 'D'),
    (136, ["Switcher('GRID','E11')"], 'E'),
    (142, ["Switcher('GRID','F11')"], 'F'),
    (148, ["Switcher('GRID','A12')"], 'A'),
    (154, ["Switcher('M003')", "Switcher('P004')", "Switcher('SLOW')", "Switcher('O001')"], 'lit1'),
    (160, ["Switcher('M004')", "Switcher('P003')", "Switcher('FAST')", "Switcher('ODV1')"], 'lit2'),
    (166, ["Switcher('MDV1')", "Switcher('PDV2')", "Switcher('O002')"], 'dv'),
    (172, ["Switcher('MBKG')", "Switcher('PBKG')", "Switcher('OBKG')"], 'bkg'),
]
lines = ["/* vtshots20.rexx - generated */", "if ~show('L','rexxsupport.library') then call addlib('rexxsupport.library',0,-30,0)",
         "do while show('P','ToasterARexx.port') = 0; call delay(25); end", "call addlib('ToasterARexx.port',0)", "call delay(300)", "signal on syntax; signal on error", "step = 0"]
for i, (t, calls, name) in enumerate(STATES):
    lines += ["L%d:" % i, "step = %d" % i, "do while time('S') < %d; call delay(5); end" % t]
    for c in calls: lines += ["r = %s" % c, "call delay(20)"]
lines += ["L%d:" % len(STATES), "exit", "syntax:", "error:", "signal on syntax", "signal on error", "signal value 'L'||(step+1)"]
rexx = os.path.join(AMIGA, 'sys1994', 'S', 'vtshots20.rexx')
open(rexx, 'w', newline='\n').write('\n'.join(lines) + '\n')
launch = ('assign Effects: Toast:Toaster/Effects\nassign ToasterFonts: Toast:Toaster/ToasterFonts\n'
          'assign AuxLibs: Toast:Toaster/AuxLibs\nexecute s:gotoast\ncd Toast:Toaster\nstack 100000\n'
          'setclock load\nrun >NIL: sys:system/RexxMast\nwait 2\nrun >NIL: rx s:vtshots20.rexx\nswitcher\n')
cmd = [EXE, '--config', os.environ.get('VTCFG', 'a3000-toaster20-trace.toml'), '--noaudio', '--rtc-time', '2026-01-01 00:00:00',
       '--key-after', '60', 'rami', '400', '--press-after', '60.1', 'e', '--type-after', '62', 'newshell\n', '--type-after', '68', launch,
       '--screenshot-after', '186', os.path.join(OUT, 'end20.png'), '--control-gui', '127.0.0.1:0', '--control-info', ctl_info]
if os.environ.get('VTDUMP'): cmd += ['--dump-frames', os.environ['VTDUMP'], '--dump-start', os.environ.get('VTDUMP_AT', '112'), '--dump-count', os.environ.get('VTDUMP_N', '6')]
env = dict(os.environ); env.pop('COPPERLINE_DIAG_TOASTER', None); env['COPPERLINE_DBG_RR_BUDGET_MB'] = '16'

def control(method, params=None):
    info = json.load(open(ctl_info)); host, port = info['listen'].rsplit(':', 1)
    with socket.create_connection((host, int(port)), timeout=20) as c:
        f = c.makefile('rw', encoding='utf-8', newline='\n')
        f.write(json.dumps({'jsonrpc': '2.0', 'id': 1, 'method': 'auth', 'params': {'token': info['token']}}) + '\n'); f.flush(); f.readline()
        f.write(json.dumps({'jsonrpc': '2.0', 'id': 2, 'method': method, 'params': params or {}}) + '\n'); f.flush()
        return json.loads(f.readline())

os.chdir(AMIGA)
proc = subprocess.Popen(cmd, stdout=open(os.path.join(OUT, 'run20.log'), 'w'), stderr=subprocess.STDOUT, env=env)
while not os.path.exists(ctl_info) and proc.poll() is None: time.sleep(1)
st = control('status'); print('status:', json.dumps(st)[:200])
moved = False
def emu_seconds():
    r = control('status').get('result', {})
    for k in ('emulated_seconds', 'seconds', 'emu_seconds'):
        if k in r: return float(r[k])
    for k in ('frames', 'frame', 'field'):
        if k in r: return float(r[k]) / 59.94
    return None
for t, calls, name in STATES:
    while proc.poll() is None:
        s = emu_seconds()
        if s is None: print('no time in status; sleeping'); time.sleep(4); break
        if s >= t + 3.5: break
        time.sleep(0.5)
    if not moved:                                          # drive the pointer off the bottom right of the screen (the Switcher recentres it when it opens)
        for k in range(30): control('input.mouse', {'dx': 40, 'dy': 20})
        time.sleep(1.0); moved = True
    r = control('capture.screenshot', {'path': os.path.join(OUT, 'panel20-%s.png' % name), 'native': True})
    print(name, json.dumps(r)[:200], flush=True)
    r = control('capture.screenshot', {'path': os.path.join(OUT, 'panel20r-%s.png' % name)})          # the rendered (deinterlaced) frame
    print(name, 'rendered', json.dumps(r)[:120], flush=True)
try: proc.wait(timeout=120)
except subprocess.TimeoutExpired: proc.terminate()
print('done')
