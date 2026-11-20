# SPDX-License-Identifier: GPL-3.0-or-later
"""Check the web build against the native engine: the page (web/dist, served over HTTP) is driven field by field in a
headless browser through its ?test hook and the FNV hash of every composed Program frame is compared with the native
build of the same engine (ref.exe, built by build_ref.bat) on the same two pictures and the same packed recording.
Then two pictures of the page are rendered to files for a look (phone landscape, desktop); nothing is captured from
the screen.

    python check.py [--cells A31,B23,...] [--speed M] [--browser chrome|msedge|chromium] [--tbar] [--no-shots]
"""
import json, os, re, subprocess, sys, threading, time
from http.server import ThreadingHTTPServer, SimpleHTTPRequestHandler

HERE = os.path.dirname(os.path.abspath(__file__))
WEB = os.path.dirname(HERE)
DIST = os.path.join(WEB, 'dist')
OUT = os.path.join(HERE, 'out')
REF = os.path.join(HERE, 'build', 'ref.exe')
PIC = os.path.join(HERE, 'pictures')

def arg(name, default):
    if name in sys.argv: return sys.argv[sys.argv.index(name) + 1]
    return default

class Quiet(SimpleHTTPRequestHandler):
    def log_message(self, *a): pass
    def end_headers(self):
        self.send_header('Cache-Control', 'no-store'); super().end_headers()

def serve(root):
    srv = ThreadingHTTPServer(('127.0.0.1', 0), lambda *a, **k: Quiet(*a, directory=root, **k))
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    return srv, srv.server_address[1]

def run_ref(cell, speed, tbar):
    script = os.path.join(DIST, 'scripts', '%s.%s.lzma' % (cell, speed))
    cmd = [REF, os.path.join(WEB, '..', 'shell', 'skin20.dat'), os.path.join(WEB, '..', 'shell', 'grid20.dat'),
           os.path.join(PIC, 'in1.ppm'), os.path.join(PIC, 'in2.ppm'), cell, speed, script, '10'] + (['--tbar'] if tbar else [])
    fs = json.load(open(os.path.join(DIST, 'assets', 'index.json'))).get('framestores', [])     # the page preloads these into DV1 / DV2
    for f in fs:
        if f.get('bank') in (0, 1): cmd += ['--fs%d' % (f['bank'] + 1), os.path.join(WEB, '..', 'framestores', f['name'])]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode: raise SystemExit('ref failed: ' + r.stderr + r.stdout)
    frames = re.findall(r'^(idle|frame) (\d+) ([0-9a-f]{8})$', r.stdout, re.M)
    panel = re.search(r'^panel ([0-9a-f]{8})$', r.stdout, re.M).group(1)
    status = re.search(r'^status: (.*)$', r.stdout, re.M).group(1)
    tail = re.search(r'^main (\d) prev (\d) fields (\d+) frames (\d+)$', r.stdout, re.M)
    return [(a, int(b), c) for a, b, c in frames], panel, status, tail.groups()

def main():
    cells = arg('--cells', 'A31,B23,A33,B37').split(',')
    speed = arg('--speed', 'M')
    browser = arg('--browser', 'chrome')
    tbar = '--tbar' in sys.argv
    shots = '--no-shots' not in sys.argv
    os.makedirs(OUT, exist_ok=True)
    from playwright.sync_api import sync_playwright
    srv, port = serve(WEB)
    base = 'http://127.0.0.1:%d/dist/index.html?test=1' % port
    fails = 0
    with sync_playwright() as pw:
        try: b = pw.chromium.launch(channel=browser) if browser != 'chromium' else pw.chromium.launch()
        except Exception as e:
            print('%s not available (%s), trying the bundled chromium' % (browser, str(e).splitlines()[0])); b = pw.chromium.launch()
        for cell in cells:
            page = b.new_page(viewport={'width': 1280, 'height': 720})
            logs = []
            page.on('console', lambda m: logs.append(m.text))
            page.goto(base)
            page.wait_for_function('window.NT && window.NT.loaded', timeout=60000)
            page.evaluate('NT.setInputImage(0, "../test/pictures/in1.png", "in1")')
            page.evaluate('NT.setInputImage(1, "../test/pictures/in2.png", "in2")')
            page.evaluate('NT.bus(0, 1); NT.bus(1, 2)')
            got = page.evaluate('''async (args) => {
                const [cell, speed, tbar] = args, out = [];
                for (let k = 0; k < 10; k++) if (NT.field()) out.push(['idle', k, NT.programHash()]);
                NT.select(cell); NT.speed(speed);
                if (!await NT.ready()) return { error: 'the recordings did not arrive: ' + NT.status() };
                let frames = 0, k = 0;
                if (!tbar) {
                    NT.auto();
                    while (NT.get('RUNNING') || k < 4) { if (NT.field()) out.push(['frame', frames++, NT.programHash()]); if (!NT.get('RUNNING')) k++; }
                } else {
                    NT.tbar('down', 320.0);
                    for (let step = 0; step <= 100; step++) { NT.tbar('move', 320.0 + step * 1.3); if (NT.field()) out.push(['frame', frames++, NT.programHash()]); }
                    NT.tbar('move', 500.0); NT.tbar('up');
                    for (let j = 0; j < 6; j++) if (NT.field()) out.push(['frame', frames++, NT.programHash()]);
                }
                return { frames: out, panel: NT.panelHash(), status: NT.status(), main: NT.get('MAIN'), prev: NT.get('PREV'), fields: NT.get('FIELDS'), nframes: NT.get('FRAMES') };
            }''', [cell, speed, tbar])
            if 'error' in got: print('%s: FAIL %s' % (cell, got['error'])); fails += 1; page.close(); continue
            want, wpanel, wstatus, wtail = run_ref(cell, speed, tbar)
            have = [(a, int(n), '%08x' % h) for a, n, h in got['frames']]
            same = have == want
            panel_same = ('%08x' % got['panel']) == wpanel
            print('%s %s%s: %d frames, %s%s   page: %s' % (cell, speed, ' T-bar' if tbar else '', len(have), 'identical' if same else 'DIFFERENT', '' if panel_same else ', panel differs', got['status']))
            if not same:
                fails += 1
                for i in range(max(len(have), len(want))):
                    h = have[i] if i < len(have) else None; w = want[i] if i < len(want) else None
                    if h != w: print('   first difference at %d: page %s, native %s' % (i, h, w)); break
                print('   native: %s   page: main %s prev %s fields %s frames %s / native main %s prev %s fields %s frames %s' % (wstatus, got['main'], got['prev'], got['fields'], got['nframes'], *wtail))
            if not panel_same: fails += 1
            if logs: print('   console: ' + ' | '.join(logs[:5]))
            page.close()
        if shots:
            # the page as a phone in landscape and as a desktop window, mid-effect, rendered to files
            for name, vp, dpr in (('phone', {'width': 852, 'height': 393}, 3), ('desktop', {'width': 1280, 'height': 720}, 1), ('portrait', {'width': 393, 'height': 852}, 3)):
                page = b.new_page(viewport=vp, device_scale_factor=dpr)
                page.goto(base)
                page.wait_for_function('window.NT && window.NT.loaded', timeout=60000)
                page.evaluate('NT.setInputImage(0, "../test/pictures/in1.png", "100.FS.VT4000")')
                page.evaluate('NT.setInputImage(1, "../test/pictures/in2.png", "107.FS.Theater")')
                page.evaluate('''async () => { NT.select("A33"); await NT.ready(); NT.tbar("down", 326); NT.tbar("move", 372); for (let k = 0; k < 40; k++) NT.field(); NT.drawPanel(); }''')
                page.screenshot(path=os.path.join(OUT, name + '.png'))
                print('%s view: %s' % (name, os.path.join(OUT, name + '.png')))
                page.close()
        b.close()
    srv.shutdown()
    print('FAILED (%d)' % fails if fails else 'ALL IDENTICAL')
    sys.exit(1 if fails else 0)

if __name__ == '__main__':
    main()
