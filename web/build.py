# SPDX-License-Identifier: GPL-3.0-or-later
"""Build NT-Toaster for the web: the engine (libtoastercard + panel.c + web_engine.c + the LZMA decoder) to
WebAssembly with Emscripten, and the page beside it in web/dist/.

    python build.py             release build into dist/ (nt-toaster.js, nt-toaster.wasm, index.html, app.js, style.css)
    python build.py --debug     with assertions and no optimisation
    python build.py --emcc X    emcc to use (default: the emsdk in C:\\claude\\toaster\\work\\emsdk, or `emcc` on the PATH)

The effect scripts, skin, grid and framestores are packed separately by pack.py (into dist/ too); the demo
clips by media.py. Serve dist/ over HTTP (python -m http.server, Cloudflare Pages): the page fetches the wasm
and the scripts, which file:// does not allow."""
import hashlib, os, shutil, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DIST = os.path.join(HERE, 'dist')
EMSDK_EMCC = r'C:\claude\toaster\work\emsdk\upstream\emscripten\emcc.bat'

def find_emcc(arg):
    if arg: return arg
    for c in (EMSDK_EMCC, EMSDK_EMCC[:-4] + '.exe', EMSDK_EMCC[:-4]):
        if os.path.exists(c): return c
    return 'emcc'

SOURCES = [
    'libtoastercard/tc_card.c', 'libtoastercard/tc_composite.c', 'libtoastercard/tc_dve.c', 'libtoastercard/tc_framestore.c',
    'libtoastercard/tc_fsfile.c', 'libtoastercard/tc_fx.c', 'libtoastercard/tc_lines.c', 'libtoastercard/tc_regs.c',
    'shell/panel.c', 'web/engine/web_engine.c', 'web/engine/lzma/LzmaDec.c',
]
EXPORTS = ['_malloc', '_free']

def main():
    debug = '--debug' in sys.argv
    emcc = find_emcc(sys.argv[sys.argv.index('--emcc') + 1] if '--emcc' in sys.argv else None)
    os.makedirs(DIST, exist_ok=True)
    out = os.path.join(DIST, 'nt-toaster.js')
    cmd = [emcc, '-std=gnu99', '-Wall', '-Wno-unused-function',
           '-O0' if debug else '-O3',
           '-sMODULARIZE=1', '-sEXPORT_NAME=createNT', '-sENVIRONMENT=web', '-sFILESYSTEM=0',
           '-sALLOW_MEMORY_GROWTH=1', '-sINITIAL_MEMORY=96MB', '-sMAXIMUM_MEMORY=2GB', '-sSTACK_SIZE=1MB',
           '-sEXPORTED_FUNCTIONS=' + ','.join(EXPORTS),
           '-sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPU32,HEAPF32,UTF8ToString,stringToUTF8,lengthBytesUTF8',
           '-sASSERTIONS=' + ('1' if debug else '0'), '-sMALLOC=emmalloc', '-sINCOMING_MODULE_JS_API=locateFile,instantiateWasm,print,printErr',
           '--no-entry', '-o', out] + [os.path.join(ROOT, s) for s in SOURCES]
    print(' '.join(os.path.basename(c) if c.endswith('.c') else c for c in cmd))
    r = subprocess.run(cmd, cwd=ROOT)
    if r.returncode: sys.exit(r.returncode)
    for f in ('index.html', 'app.js', 'style.css', '.htaccess'):
        shutil.copy(os.path.join(HERE, 'site', f), DIST)
    # cache busting: the page names the engine and its own script with a hash of their content
    def h(p): return hashlib.sha1(open(p, 'rb').read()).hexdigest()[:10]
    html = open(os.path.join(DIST, 'index.html'), encoding='utf-8').read()
    html = html.replace('nt-toaster.js?v=', 'nt-toaster.js?v=' + h(out)).replace('app.js?v=', 'app.js?v=' + h(os.path.join(DIST, 'app.js'))).replace('style.css?v=', 'style.css?v=' + h(os.path.join(DIST, 'style.css')))
    open(os.path.join(DIST, 'index.html'), 'w', encoding='utf-8', newline='\n').write(html)
    js = open(out, encoding='utf-8').read()
    js = js.replace('nt-toaster.wasm', 'nt-toaster.wasm?v=' + h(os.path.join(DIST, 'nt-toaster.wasm')))
    open(out, 'w', encoding='utf-8', newline='\n').write(js)
    open(os.path.join(DIST, '_headers'), 'w', newline='\n').write(
        # Cloudflare joins the headers of every rule that matches, so each folder rule detaches (!) the page-wide one;
        # the lists (index.json) change in place and keep a short time, while the files they name carry a hash
        '/*\n  Cache-Control: public, max-age=3600\n'
        + ''.join('/%s/*\n  ! Cache-Control\n  Cache-Control: public, max-age=31536000, immutable\n%s'
                  '/%s/index.json\n  ! Cache-Control\n  Cache-Control: public, max-age=300\n'
                  % (d, '  Access-Control-Allow-Origin: *\n' if d == 'media' else '', d) for d in ('scripts', 'assets', 'media')))
    for f in ('nt-toaster.js', 'nt-toaster.wasm'):
        print('%-16s %8d bytes' % (f, os.path.getsize(os.path.join(DIST, f))))

if __name__ == '__main__':
    main()
