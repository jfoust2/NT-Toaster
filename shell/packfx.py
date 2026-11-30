# SPDX-License-Identifier: GPL-3.0-or-later
"""Pack effect recordings for a release: every NAME.fxs (FXS2 or FXS3) in SRC becomes NAME.fxz in DST, the same
script with its body unpacked and the whole file LZMA-compressed, about five times smaller. NT-Toaster (built with
TC_LZMA) reads .fxz wherever it reads .fxs; the format is the web version's .lzma (see libtoastercard/tc_fx.h):

    u32 LE raw length | LZMA-alone stream (lc3 lp0 pb2, 8 MB dictionary) of: the header with bit 7 of the
    generation byte set (body stored raw) | the meta JSON | the body

    python packfx.py SRC DST [--jobs N]
Files already packed from an unchanged source (DST newer than SRC) are skipped."""
import glob, lzma, os, struct, sys, zlib
from concurrent.futures import ProcessPoolExecutor

FILTERS = [{'id': lzma.FILTER_LZMA1, 'preset': 6, 'dict_size': 8 << 20}]

def pack(fxs):
    """The .fxz bytes of a .fxs file's bytes."""
    if fxs[:4] == b'FXS2': at = 5                   # magic, generation
    elif fxs[:4] == b'FXS3': at = 6                 # magic, generation, run format
    else: raise ValueError('not an FXS2/FXS3 script')
    ml = struct.unpack('<H', fxs[at + 2:at + 4])[0]  # after u16 nfields: u16 metalen
    head = at + 4 + ml
    body = fxs[head:] if fxs[4] & 0x80 else zlib.decompress(fxs[head:])
    raw = fxs[:4] + bytes([fxs[4] | 0x80]) + fxs[5:head] + body
    return struct.pack('<I', len(raw)) + lzma.compress(raw, format=lzma.FORMAT_ALONE, filters=FILTERS)

def job(a):
    src, dst = a
    out = pack(open(src, 'rb').read())
    tmp = dst + '.tmp'; open(tmp, 'wb').write(out); os.replace(tmp, dst)
    return os.path.getsize(src), len(out)

def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    jobs = int(sys.argv[sys.argv.index('--jobs') + 1]) if '--jobs' in sys.argv else max(1, (os.cpu_count() or 2) - 2)
    if '--jobs' in sys.argv: args.remove(str(jobs))
    src, dst = args
    os.makedirs(dst, exist_ok=True)
    todo = []
    for f in sorted(glob.glob(os.path.join(src, '*.fxs'))):
        d = os.path.join(dst, os.path.basename(f)[:-4] + '.fxz')
        if os.path.exists(d) and os.path.getmtime(d) >= os.path.getmtime(f): continue
        todo.append((f, d))
    print('%s: %d to pack, %d jobs' % (src, len(todo), jobs), flush=True)
    a = b = 0
    with ProcessPoolExecutor(jobs) as ex:
        for k, (x, y) in enumerate(ex.map(job, todo, chunksize=4)):
            a += x; b += y
            if (k + 1) % 100 == 0: print('  %d / %d' % (k + 1, len(todo)), flush=True)
    if todo: print('packed %.0f MB -> %.0f MB' % (a / 1e6, b / 1e6))

if __name__ == '__main__':
    main()
