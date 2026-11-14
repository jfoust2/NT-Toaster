# SPDX-License-Identifier: GPL-3.0-or-later
"""Native-resolution pictures of the Toaster 3.1 Switcher panel in several states, for the NT-Toaster skin.

Boots the emulated A4000 with the Switcher (config a4000-toaster31-trace.toml), drives it by ARexx
(a generated script that changes speed, buses, grid page at fixed emulated seconds) and takes
`capture.screenshot {"native": true}` through the emulator's control port at the right moments.
Output: C:/claude/toaster/NT-Toaster/shell/skin/shots/panel31-<state>.png"""
import subprocess, os, sys, json, socket, time
AMIGA = r'C:\claude\toaster\amiga'
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'shots')
os.makedirs(OUT, exist_ok=True)
EXE = os.environ.get('VTEXE', r'C:\claude\toaster\Video-toaster-flyer-main\target\release\copperline.exe')
ctl_info = os.path.join(OUT, 'control.json')
try: os.remove(ctl_info)
except OSError: pass

# states: (emulated second, ARexx calls, screenshot name)   -- the Switcher is up at about 100 s
STATES = [
    (112, ["Switcher('M001')", "Switcher('P002')", "Switcher('MEDM')", "Switcher('CHGR','A')"], 'idle-M-1-2-A'),
    (118, ["Switcher('SLOW')", "Switcher('M003')", "Switcher('P004')", "Switcher('CHGR','B')"], 'S-3-4-B'),
    (124, ["Switcher('FAST')", "Switcher('M002')", "Switcher('P001')", "Switcher('CHGR','C')"], 'F-2-1-C'),
    (130, ["Switcher('MDV1')", "Switcher('PDV2')", "Switcher('CHGR','D')"], 'DV1-DV2-D'),
    (136, ["Switcher('M004')", "Switcher('P003')", "Switcher('FREZ')", "Switcher('CHGR','E')"], 'frozen-4-3-E'),
    (142, ["Switcher('FREZ')", "Switcher('KEYM')", "Switcher('CHGR','F')"], 'key-F'),
    (148, ["Switcher('KEYM')", "Switcher('CHGR','G')"], 'G'),
    (154, ["Switcher('CHGR','H')"], 'H'),
    (160, ["Switcher('CHGR','I')"], 'I'),
    (166, ["Switcher('M001')"], 'page-I'),
    (172, ["Switcher('MEDM')", "Switcher('M001')", "Switcher('P002')", "Switcher('CHGR','A')"], 'base'),
]
lines = ["/* vtshots31.rexx - generated */", "if ~show('L','rexxsupport.library') then call addlib('rexxsupport.library',0,-30,0)",
         "do while show('P','ToasterARexx.port') = 0; call delay(25); end", "call addlib('ToasterARexx.port',0)", "signal on syntax; signal on error", "step = 0"]
for i, (t, calls, name) in enumerate(STATES):
    lines += ["L%d:" % i, "step = %d" % i, "do while time('S') < %d; call delay(5); end" % t] + ["r = %s" % c for c in calls]
lines += ["L%d:" % len(STATES), "exit", "syntax:", "error:", "signal on syntax", "signal on error", "signal value 'L'||(step+1)"]
rexx = os.path.join(AMIGA, 'vt30aux', 'vtshots31.rexx')
open(rexx, 'w', newline='\n').write('\n'.join(lines) + '\n')
launch = ('assign Toaster: VT3:Toaster\nassign Effects: VT3:Toaster/effects\nassign ToasterFonts: VT3:Toaster/ToasterFonts\n'
          'assign AuxLibs: VT3:Toaster/AuxLibs\nassign vt35: VT3:Toaster add\nassign LIBS: VT3:SystemStuff/libs ADD\n'
          'assign FONTS: VT3:SystemStuff/Fonts ADD\ncd VT3:Toaster\nstack 100000\nrun >NIL: sys:system/RexxMast\nwait 2\n'
          'run >NIL: sys:rexxc/rx Aux:vtshots31.rexx\nVideoToaster\n')
cmd = [EXE, '--config', os.environ.get('VTCFG', 'a4000-toaster31-trace.toml'), '--noaudio', '--rtc-time', '2026-01-01 00:00:00',
       '--key-after', '45', 'rami', '400', '--press-after', '45.1', 'e', '--type-after', '47', 'newshell\n', '--type-after', '53', launch,
       '--screenshot-after', '187', os.path.join(OUT, 'end.png'), '--control-gui', '127.0.0.1:0', '--control-info', ctl_info]
env = dict(os.environ); env.pop('COPPERLINE_DIAG_TOASTER', None); env['COPPERLINE_DBG_RR_BUDGET_MB'] = '16'

def control(method, params=None):
    info = json.load(open(ctl_info)); host, port = info['listen'].rsplit(':', 1)
    with socket.create_connection((host, int(port)), timeout=20) as c:
        f = c.makefile('rw', encoding='utf-8', newline='\n')
        f.write(json.dumps({'jsonrpc': '2.0', 'id': 1, 'method': 'auth', 'params': {'token': info['token']}}) + '\n'); f.flush(); f.readline()
        f.write(json.dumps({'jsonrpc': '2.0', 'id': 2, 'method': method, 'params': params or {}}) + '\n'); f.flush()
        return json.loads(f.readline())

os.chdir(AMIGA)
proc = subprocess.Popen(cmd, stdout=open(os.path.join(OUT, 'run.log'), 'w'), stderr=subprocess.STDOUT, env=env)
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
    if not moved and t > 115:                              # park the pointer in the bottom right corner, off the buttons
        print('pointer:', json.dumps(control('input.mouse_to', {'x': 704, 'y': 474, 'tolerance': 6, 'max_frames': 300}))[:300]); moved = True
    if name == 'base':                                     # and once more, by plain deltas, in case the servo refused
        for k in range(12): print('delta:', json.dumps(control('input.mouse', {'dx': 40, 'dy': 10}))[:100])
        time.sleep(1.0)
    r = control('capture.screenshot', {'path': os.path.join(OUT, 'panel31-%s.png' % name), 'native': True})
    print(name, json.dumps(r)[:120], flush=True)
    r = control('capture.screenshot', {'path': os.path.join(OUT, 'panel31r-%s.png' % name)})          # the rendered (deinterlaced) frame
    print(name, json.dumps(r)[:200], flush=True)
try: proc.wait(timeout=120)
except subprocess.TimeoutExpired: proc.terminate()
print('done')
