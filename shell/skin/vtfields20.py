# SPDX-License-Identifier: GPL-3.0-or-later
"""Rapid captures of consecutive raw fields of the Toaster 2.0 Switcher screen, to see how the fields relate
(what the emulator's deinterlacer weaves). Boots like vtshots20.py, waits for the Switcher, then takes N
`capture.screenshot` frames as fast as the control port allows into shots/fields20/f-NNN.png (716x285)."""
import subprocess, os, sys, json, socket, time
AMIGA = r'C:\claude\toaster\amiga'
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'shots', 'fields20'); os.makedirs(OUT, exist_ok=True)
EXE = os.environ.get('VTEXE', r'C:\claude\toaster\Video-toaster-flyer-main\target\release\copperline.exe')
ctl_info = os.path.join(OUT, 'control.json')
try: os.remove(ctl_info)
except OSError: pass
N = int(os.environ.get('VTN', '40')); AT = float(os.environ.get('VTAT', '116'))
launch = ('assign Effects: Toast:Toaster/Effects\nassign ToasterFonts: Toast:Toaster/ToasterFonts\n'
          'assign AuxLibs: Toast:Toaster/AuxLibs\nexecute s:gotoast\ncd Toast:Toaster\nstack 100000\n'
          'setclock load\nswitcher\n')
cmd = [EXE, '--config', os.environ.get('VTCFG', 'a3000-toaster20-skin.toml'), '--noaudio', '--rtc-time', '2026-01-01 00:00:00',
       '--key-after', '60', 'rami', '400', '--press-after', '60.1', 'e', '--type-after', '62', 'newshell\n', '--type-after', '68', launch,
       '--screenshot-after', str(AT + 20), os.path.join(OUT, 'end.png'), '--control-gui', '127.0.0.1:0', '--control-info', ctl_info]
env = dict(os.environ); env.pop('COPPERLINE_DIAG_TOASTER', None); env['COPPERLINE_DBG_RR_BUDGET_MB'] = '16'

def connect():
    info = json.load(open(ctl_info)); host, port = info['listen'].rsplit(':', 1)
    c = socket.create_connection((host, int(port)), timeout=20); f = c.makefile('rw', encoding='utf-8', newline='\n')
    f.write(json.dumps({'jsonrpc': '2.0', 'id': 1, 'method': 'auth', 'params': {'token': info['token']}}) + '\n'); f.flush(); f.readline()
    return c, f
def call(f, method, params=None, id=2):
    f.write(json.dumps({'jsonrpc': '2.0', 'id': id, 'method': method, 'params': params or {}}) + '\n'); f.flush()
    return json.loads(f.readline())

os.chdir(AMIGA)
proc = subprocess.Popen(cmd, stdout=open(os.path.join(OUT, 'run.log'), 'w'), stderr=subprocess.STDOUT, env=env)
while not os.path.exists(ctl_info) and proc.poll() is None: time.sleep(1)
c, f = connect()
def emu_seconds():
    r = call(f, 'status').get('result', {})
    for k in ('emulated_seconds', 'seconds', 'emu_seconds'):
        if k in r: return float(r[k])
    for k in ('frames', 'frame', 'field'):
        if k in r: return float(r[k]) / 59.94
    return None
while proc.poll() is None:
    s = emu_seconds()
    if s is None or s >= AT: break
    time.sleep(0.5)
for k in range(30): call(f, 'input.mouse', {'dx': 40, 'dy': 20})
time.sleep(1.0)
t0 = time.time(); stamps = []
for k in range(N):
    r = call(f, 'capture.screenshot', {'path': os.path.join(OUT, 'f-%03d.png' % k)}, id=10 + k)
    stamps.append(time.time() - t0)
print('took %d frames in %.2f s (%.1f ms each)' % (N, stamps[-1], 1000 * stamps[-1] / N))
r = call(f, 'capture.screenshot', {'path': os.path.join(OUT, 'native.png'), 'native': True}); print('native', json.dumps(r)[:100])
c.close()
try: proc.wait(timeout=60)
except subprocess.TimeoutExpired: proc.terminate()
print('done')
