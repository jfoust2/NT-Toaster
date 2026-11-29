# SPDX-License-Identifier: GPL-3.0-or-later
"""The app icon: the dial of the Toaster's VTLogo test card (a framestore), on the Switcher's grey.
    python mkicon.py VTLOGO_PNG
VTLOGO_PNG is 001.FS.VTLogo decoded and aspect-corrected (752x560). Writes, beside this script:
    NT-Toaster.icon/Assets/dial.png   1024x1024, the dial alone on transparency: the layer of NT-Toaster.icon (Icon Composer;
                      macOS draws the rounded square, the grey fill and the glass)
    NT-Toaster.png    1024x1024, the finished icon in Apple's older template (an 824 px rounded square with a
                      shadow): the source of NT-Toaster.icns for macOS 14-15
and, for the Windows program:
    ../../shell/nt-toaster.ico   16..256 px: the same grey plate and dial filling the square, as Windows icons do
"""
import os, sys
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
CX, CY, R, SY = 379, 278, 286, 1.037      # the dial's centre and outer radius; it is 3.7 % squat, so the rows are stretched
GREY_TOP, GREY_BOTTOM = (150, 150, 150), (96, 96, 96)
RIM = (20, 20, 22)

def smooth(size, draw):
    """A mask drawn at 4x and scaled down, for smooth edges."""
    m = Image.new('L', (size * 4, size * 4), 0); draw(ImageDraw.Draw(m), 4); return m.resize((size, size), Image.LANCZOS)
def squircle(size, radius): return smooth(size, lambda d, k: d.rounded_rectangle((0, 0, size * k - 1, size * k - 1), radius * k, fill=255))
def disc(size): return smooth(size, lambda d, k: d.ellipse((0, 0, size * k - 1, size * k - 1), fill=255))
def ring(size, width): return smooth(size, lambda d, k: d.ellipse((0, 0, size * k - 1, size * k - 1), outline=255, width=width * k))

def dial(src, size):
    """The dial, round, `size` across, on transparency, with a thin dark rim."""
    s = src.resize((src.width, round(src.height * SY)), Image.LANCZOS); cy = CY * SY
    box = Image.new('RGB', (2 * R, 2 * R), (0, 0, 0)); box.paste(s, (round(R - CX), round(R - cy)))
    art = box.resize((size, size), Image.LANCZOS)
    art = Image.composite(Image.new('RGB', (size, size), RIM), art, ring(size, max(2, size // 220)))
    out = Image.new('RGBA', (size, size), (0, 0, 0, 0)); out.paste(art, (0, 0), disc(size))
    return out

def gradient(size, top, bottom):
    g = Image.new('RGB', (size, size)); d = ImageDraw.Draw(g)
    for y in range(size):
        t = y / (size - 1); d.line((0, y, size - 1, y), fill=tuple(round(a + (b - a) * t) for a, b in zip(top, bottom)))
    return g

def shadow_of(mask, canvas, offset, blur, strength):
    m = Image.new('L', (canvas, canvas), 0); m.paste(mask, offset)
    return m.filter(ImageFilter.GaussianBlur(blur)).point(lambda v: int(v * strength))

def main(path):
    src = Image.open(path).convert('RGB')
    # the Icon Composer layer: the dial at 92 % of the canvas (Icon Composer adds the shadow and the glass)
    layer = Image.new('RGBA', (1024, 1024), (0, 0, 0, 0)); o = (1024 - 944) // 2; layer.alpha_composite(dial(src, 944), (o, o))
    layer.save(os.path.join(HERE, 'NT-Toaster.icon', 'Assets', 'dial.png'))
    # the older template: the grey rounded square, the dial on it, the drop shadow under the square
    plate = gradient(824, GREY_TOP, GREY_BOTTOM).convert('RGBA'); d = dial(src, 760); o = (824 - 760) // 2
    sh = Image.new('RGBA', (824, 824), (0, 0, 0, 255)); sh.putalpha(shadow_of(disc(760), 824, (o, o + 10), 12, 0.5))
    plate = Image.alpha_composite(plate, sh); plate.alpha_composite(d, (o, o))
    icon = Image.new('RGBA', (1024, 1024), (0, 0, 0, 0))
    sh = Image.new('RGBA', (1024, 1024), (0, 0, 0, 255)); sh.putalpha(shadow_of(squircle(824, 185), 1024, (100, 112), 14, 0.45))
    icon = Image.alpha_composite(icon, sh)
    top = Image.new('RGBA', (1024, 1024), (0, 0, 0, 0)); top.paste(plate, (100, 100), squircle(824, 185))
    Image.alpha_composite(icon, top).save(os.path.join(HERE, 'NT-Toaster.png'))
    # Windows: the plate fills the square with a smaller corner radius; each size is drawn from the 824 plate
    win = Image.new('RGBA', (824, 824), (0, 0, 0, 0)); win.paste(plate, (0, 0), squircle(824, 110))
    sizes = [256, 64, 48, 40, 32, 24, 20, 16]
    frames = [win.resize((n, n), Image.LANCZOS) for n in sizes]
    frames[0].save(os.path.join(HERE, '..', '..', 'shell', 'nt-toaster.ico'), sizes=[(n, n) for n in sizes], append_images=frames[1:])
    print('wrote dial.png, NT-Toaster.png and shell/nt-toaster.ico')

if __name__ == '__main__':
    main(sys.argv[1])
