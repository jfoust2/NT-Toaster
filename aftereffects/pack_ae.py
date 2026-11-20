# SPDX-License-Identifier: GPL-3.0-or-later
r"""Pack the Toaster 2.0 effect recordings for the After Effects plug-in: build/scripts.bin, which build.bat
embeds in the .aex as a resource, so the plug-in is one file.

Input: the web build's packed recordings (web/dist/scripts/*.lzma + index.json, made by web/pack.py: a u32 raw
length and an LZMA stream of the FXS2 file with its body raw) and the labels from shell/grid20.dat.

scripts.bin:  'NTAE' u32 version=1 u32 count | count x entry (68 bytes) | the .lzma files back to back
entry:        cell[4] label[24] i8 default_speed (-1 S, 0 M, 1 F, 99 unknown) u8 flags (bit 0: moves the picture,
              set later by `classify.exe --write`) u16 pad | 3 x (u32 offset, u32 length, u32 fields) for S, M, F
              (length 0: no recording at that speed)
The entry order is the order of the plug-in's Effect menu and is part of saved projects: append, never reorder.
"""
import json, os, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__))
NT = os.path.dirname(HERE)
SCRIPTS = os.path.join(NT, 'web', 'dist', 'scripts')
idx = json.load(open(os.path.join(SCRIPTS, 'index.json')))['files']

labels = {}
g = open(os.path.join(NT, 'shell', 'grid20.dat'), 'rb').read()
assert g[:4] == b'NTG1'
n = struct.unpack('<H', g[4:6])[0]; at = 6
for k in range(n):
    cell = g[at:at + 4].rstrip(b'\0').decode(); label = g[at + 4:at + 24].split(b'\0')[0].decode('latin1')
    labels[cell] = label; at += 44 + 3840

cells = sorted({name.split('.')[0] for name in idx}, key=lambda c: (c[0], c[1:]))
entries, blobs, off = [], [], 0
for cell in cells:
    spd = []
    defspeed = 99
    for s in 'SMF':
        info = idx.get(f'{cell}.{s}.lzma')
        if not info:
            spd.append((0, 0, 0)); continue
        data = open(os.path.join(SCRIPTS, f'{cell}.{s}.lzma'), 'rb').read()
        spd.append((off, len(data), info['fields'])); blobs.append(data); off += len(data)
        if info.get('default_speed') is not None and defspeed == 99: defspeed = info['default_speed']
    label = labels.get(cell, cell).encode('latin1')[:23]
    e = cell.encode().ljust(4, b'\0') + label.ljust(24, b'\0') + struct.pack('<bBH', defspeed, 0, 0)
    for o, l, f in spd: e += struct.pack('<III', o, l, f)
    assert len(e) == 68, len(e)
    entries.append(e)

head = b'NTAE' + struct.pack('<II', 1, len(entries))
base = len(head) + 68 * len(entries)
# offsets in the table are from the start of the file
fixed = []
for e in entries:
    e = bytearray(e)
    for s in range(3):
        o, l, f = struct.unpack_from('<III', e, 32 + 12 * s)
        if l: struct.pack_into('<I', e, 32 + 12 * s, o + base)
    fixed.append(bytes(e))
os.makedirs(os.path.join(HERE, 'build'), exist_ok=True)
out = os.path.join(HERE, 'build', 'scripts.bin')
with open(out, 'wb') as f:
    f.write(head); f.write(b''.join(fixed)); f.write(b''.join(blobs))
print('scripts.bin: %d effects, %d recordings, %.1f MB' % (len(entries), len(blobs), os.path.getsize(out) / 1e6))
