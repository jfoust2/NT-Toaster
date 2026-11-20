# SPDX-License-Identifier: GPL-3.0-or-later
"""Pack the data the web page fetches into web/dist/:

    scripts/<CELL>.<S>.lzma   one per recorded effect and speed: the FXS2 container with its body left raw
                              (generation byte bit 7), the whole file as one LZMA stream (lzma preset 6,
                              8 MB dictionary, about four times smaller than the zlib bodies), prefixed with
                              the raw length (u32 LE). web_engine.c unpacks it with LzmaDec.
    scripts/index.json        the manifest: per cell the speeds recorded, each file's size and hash, the
                              effect's own default speed and run fields, so the page knows what exists
                              without fetching anything.
    assets/skin20.dat.z       the Switcher 2.0 skin (NTS1), as a zlib stream (inflated in the wasm)
    assets/grid20.dat.z       the grid (NTG1), the same way
    assets/fs/<name>.z        the framestore files preloaded into DV1 and DV2 (zlib)
    assets/index.json         what is in assets/

    python pack.py [--scripts DIR] [--skin FILE] [--grid FILE] [--fs FILE ...] [--jobs N] [--only CELL ...]

Defaults: player/scripts/2.0, shell/skin20.dat, shell/grid20.dat, and the framestores in DEFAULT_FS (the first two,
Vermeer and Laura, preloaded into DV1 and DV2; KiKi.VT, VTLogo, Frankie, Babylon5 and Theater from John's drives on demand).
Already packed scripts whose source is unchanged (same size and mtime in the manifest) are kept."""
import glob, hashlib, json, lzma, os, re, struct, sys, zlib
from concurrent.futures import ProcessPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DIST = os.path.join(HERE, 'dist')
FS2 = 'C:/claude/toaster/framestores/toaster2-ilbm-752x480'
DEFAULT_FS = [os.path.join(ROOT, 'framestores', '020.FS.Vermeer'), os.path.join(ROOT, 'framestores', '021.FS.Laura'),
              os.path.join(FS2, 'A2000-DHJ-Toast-framestore-1994tape', '000.FS.KiKi.VT'), os.path.join(FS2, 'A2000-DHJ-Toast-framestore-1994tape', '001.FS.VTLogo'),
              os.path.join(FS2, 'A2000-dh12-Prg-framestore', '014.FS.Frankie'), os.path.join(FS2, 'A4000-TOASTER4000-Framestore', '101.FS.Babylon5'),
              os.path.join(FS2, 'A4000-TOASTER4000-Framestore', '107.FS.Theater')]
FILTERS = [{'id': lzma.FILTER_LZMA1, 'preset': 6, 'dict_size': 8 << 20}]

def arg(name, default):
    if name in sys.argv:
        i = sys.argv.index(name); return sys.argv[i + 1]
    return default

def args_list(name):
    out = []
    if name in sys.argv:
        for a in sys.argv[sys.argv.index(name) + 1:]:
            if a.startswith('--'): break
            out.append(a)
    return out

def meta_of(fxs):
    """The FXS2 header fields and the meta JSON of a recording."""
    assert fxs[:4] == b'FXS2', 'not an FXS2 script'
    gen = fxs[4]; nfields, ml = struct.unpack('<HH', fxs[5:9])
    meta = fxs[9:9 + ml].decode('latin1')
    return gen, nfields, meta, 9 + ml

def pack_one(job):
    src, dst = job
    fxs = open(src, 'rb').read()
    gen, nfields, meta, at = meta_of(fxs)
    body = zlib.decompress(fxs[at:])
    raw = b'FXS2' + bytes([gen | 0x80]) + fxs[5:at] + body
    packed = lzma.compress(raw, format=lzma.FORMAT_ALONE, filters=FILTERS)
    out = struct.pack('<I', len(raw)) + packed
    open(dst, 'wb').write(out)
    try: m = json.loads(meta)
    except Exception: m = {}
    sel = int(m.get('select_fields', 0) or 0)
    ds = m.get('default_speed', None)
    return os.path.basename(dst), {'size': len(out), 'raw': len(raw), 'fields': nfields - sel, 'default_speed': ds, 'sha': hashlib.sha1(out).hexdigest()[:10],
                                   'src_size': len(fxs), 'src_mtime': int(os.path.getmtime(src))}

def main():
    scripts = arg('--scripts', os.path.join(ROOT, 'player', 'scripts', '2.0'))
    skin = arg('--skin', os.path.join(ROOT, 'shell', 'skin20.dat'))
    grid = arg('--grid', os.path.join(ROOT, 'shell', 'grid20.dat'))
    fs = args_list('--fs') or DEFAULT_FS
    jobs = int(arg('--jobs', str(max(1, (os.cpu_count() or 2) - 2))))
    only = set(c.upper() for c in args_list('--only'))
    sdir = os.path.join(DIST, 'scripts'); adir = os.path.join(DIST, 'assets'); fdir = os.path.join(adir, 'fs')
    for d in (sdir, adir, fdir): os.makedirs(d, exist_ok=True)

    # assets
    index = {}
    for name, path in (('skin', skin), ('grid', grid)):
        data = open(path, 'rb').read(); z = zlib.compress(data, 9)
        fn = os.path.basename(path) + '.z'; open(os.path.join(adir, fn), 'wb').write(z)
        index[name] = {'file': fn, 'size': len(z), 'raw': len(data), 'sha': hashlib.sha1(z).hexdigest()[:10]}
        print('%-20s %9d -> %8d' % (fn, len(data), len(z)))
    index['framestores'] = []
    for k, path in enumerate(fs):                      # the first two are preloaded into DV1 and DV2; the rest load on demand
        data = open(path, 'rb').read(); z = zlib.compress(data, 9)
        fn = os.path.basename(path) + '.z'; open(os.path.join(fdir, fn), 'wb').write(z)
        name = os.path.basename(path); label = name.split('.FS.', 1)[-1]
        index['framestores'].append({'bank': k if k < 2 else None, 'name': name, 'label': label, 'file': 'fs/' + fn, 'size': len(z), 'raw': len(data), 'sha': hashlib.sha1(z).hexdigest()[:10]})
        print('%-20s %9d -> %8d' % (fn, len(data), len(z)))
    json.dump(index, open(os.path.join(adir, 'index.json'), 'w'), indent=1)

    # scripts
    mpath = os.path.join(sdir, 'index.json')
    manifest = json.load(open(mpath)) if os.path.exists(mpath) else {}
    files = manifest.get('files', {})
    todo = []
    for src in sorted(glob.glob(os.path.join(scripts, '*.fxs'))):
        m = re.match(r'([A-Z]\d\d)_.*\.([SMF])\.fxs$', os.path.basename(src))
        if not m: continue
        cell, sp = m.group(1), m.group(2)
        if only and cell not in only: continue
        dst = os.path.join(sdir, '%s.%s.lzma' % (cell, sp))
        old = files.get(os.path.basename(dst))
        if old and os.path.exists(dst) and old.get('src_size') == os.path.getsize(src) and old.get('src_mtime') == int(os.path.getmtime(src)): continue
        todo.append((src, dst))
    print('%d scripts to pack with %d jobs' % (len(todo), jobs))
    done = 0
    with ProcessPoolExecutor(jobs) as ex:
        for name, info in ex.map(pack_one, todo, chunksize=1):
            files[name] = info; done += 1
            if done % 25 == 0 or done == len(todo):
                print('  %d/%d  %s %d -> %d' % (done, len(todo), name, info['raw'], info['size']), flush=True)
                json.dump({'files': files}, open(mpath, 'w'))
    # the per-cell table the page uses
    cells = {}
    for name, info in sorted(files.items()):
        cell, sp = name.split('.')[0], name.split('.')[1]
        c = cells.setdefault(cell, {'speeds': '', 'fields': {}, 'size': {}, 'sha': {}, 'default_speed': None})
        if sp not in c['speeds']: c['speeds'] += sp
        c['fields'][sp] = info['fields']; c['size'][sp] = info['size']; c['sha'][sp] = info['sha']
    for cell, c in cells.items():                       # the effect's own default speed, from the first recording that says (M, then S, then F, as the shell)
        for sp in 'MSF':
            ds = files.get('%s.%s.lzma' % (cell, sp), {}).get('default_speed')
            if ds is not None and ds != '': c['default_speed'] = {-1: 'S', 0: 'M', 1: 'F'}.get(int(ds), 'M'); break
        c['speeds'] = ''.join(s for s in 'SMF' if s in c['speeds'])
    json.dump({'files': files, 'cells': cells}, open(mpath, 'w'))
    total = sum(i['size'] for i in files.values())
    print('%d scripts, %d cells, %.1f MB packed (%.2f GB raw)' % (len(files), len(cells), total / 1e6, sum(i['raw'] for i in files.values()) / 1e9))

if __name__ == '__main__':
    main()
