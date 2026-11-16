# SPDX-License-Identifier: GPL-3.0-or-later
"""Build grid20.dat for the NT-Toaster shell from the user's Toaster 2.0 install: for each of the 192
grid cells its label, effect file name and the 80x48 button icon (2 planes, word-interleaved, at offset
0x130 of the effect module). The shipped grid20.dat was made this way; run it on your own install to rebuild it.
File: 'NTG1' u16 count | per cell: cell[4] label[20] file[20] icon[3840] (palette indexes 0..3)."""
import json, os, struct, sys
slots = json.load(open(r'C:\claude\toaster\NT-Toaster\player\slots20.json'))
effects = sys.argv[1] if len(sys.argv) > 1 else r'C:\claude\toaster\amiga\toaster-dhj\Toaster\Effects'
out = bytearray(b'NTG1' + struct.pack('<H', len(slots)))
missing = 0
for s in slots:
    icon = bytes([2]) * 3840 if not s['file'] else bytes(3840)   # an empty cell: the panel grey
    p = os.path.join(effects, s['file'])
    if s['file'] and os.path.exists(p):
        d = open(p, 'rb').read()[0x130:0x130 + 960]
        if len(d) == 960:
            px = bytearray(3840)
            for y in range(48):
                for wx in range(5):                       # 5 words of 16 pixels per plane row
                    o = (y * 5 + wx) * 4
                    p0 = int.from_bytes(d[o:o + 2], 'big'); p1 = int.from_bytes(d[o + 2:o + 4], 'big')
                    for b in range(16):
                        px[y * 80 + wx * 16 + b] = ((p0 >> (15 - b)) & 1) | (((p1 >> (15 - b)) & 1) << 1)
            icon = bytes(px)
    else:
        missing += 1
    out += s['cell'].encode().ljust(4, b'\0') + s['label'].encode('latin1')[:19].ljust(20, b'\0') + s['file'].encode('latin1')[:19].ljust(20, b'\0') + icon
open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'grid20.dat'), 'wb').write(out)
print('grid20.dat: %d cells, %d without an effect file, %d bytes' % (len(slots), missing, len(out)))
