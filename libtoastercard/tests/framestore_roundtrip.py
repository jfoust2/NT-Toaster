# SPDX-License-Identifier: GPL-3.0-or-later
"""Check libtoastercard's composite encoder against a real Toaster framestore.

Usage: framestore_roundtrip.py FRAMESTORE_FILE DECODED_PNG
Encodes the decoded 752x480 picture line by line with tc_encode_line and compares the samples
with the file's own normal and complemented copies; then decodes the file's samples with
tc_decode_line and compares with the PNG.
"""
import ctypes, sys, os
import numpy as np
from PIL import Image
sys.path.insert(0, r'C:\Code\amiga')
import convert_images as ci

here = os.path.dirname(os.path.abspath(__file__))
lib = ctypes.CDLL(os.path.join(here, '..', 'build', 'toastercard.dll'))
lib.tc_encode_line.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_void_p]
lib.tc_decode_line.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_size_t, ctypes.c_void_p]

fs_path, png_path = sys.argv[1], sys.argv[2]
d = open(fs_path, 'rb').read(); form, ch = ci.iff_chunks(d); bits, _ = ci.bitplanes(form, ch)
g, _ = ci.toaster_groups(bits, ch[b'PLTP']); k = sorted(g)
normal, comp = g[k[0]].astype(np.uint8), g[k[1]].astype(np.uint8)
H, W = normal.shape
pic = np.asarray(Image.open(png_path).convert('RGB'))
assert pic.shape[:2] == (H, W), (pic.shape, normal.shape)
rgba = np.zeros((H, W), np.uint32)
rgba[:] = pic[:, :, 0].astype(np.uint32) | (pic[:, :, 1].astype(np.uint32) << 8) | (pic[:, :, 2].astype(np.uint32) << 16) | 0xFF000000

enc_n = np.zeros((H, W), np.uint8); enc_c = np.zeros((H, W), np.uint8)
for y in range(H):
    row = np.ascontiguousarray(rgba[y]); n = np.zeros(W, np.uint8); c = np.zeros(W, np.uint8)
    lib.tc_encode_line(row.ctypes.data, W, y, n.ctypes.data, c.ctypes.data)
    enc_n[y] = n; enc_c[y] = c
sl = (slice(20, 460), slice(40, 720))
dn = np.abs(enc_n.astype(int) - normal.astype(int))[sl]; dc = np.abs(enc_c.astype(int) - comp.astype(int))[sl]
print('encode vs file: normal mean |diff| %.2f (max %d)  complemented mean |diff| %.2f (max %d)' % (dn.mean(), dn.max(), dc.mean(), dc.max()))
# luma / chroma view like fsrawcompare
Ya, Ca = (enc_n.astype(float) + enc_c) / 2, (enc_n.astype(float) - enc_c) / 2
Yb, Cb = (normal.astype(float) + comp) / 2, (normal.astype(float) - comp) / 2
print('luma mean diff %+.2f  chroma corr %.4f' % ((Ya - Yb)[sl].mean(), np.corrcoef(Ca[sl].ravel(), Cb[sl].ravel())[0, 1]))

dec = np.zeros((H, W), np.uint32)
for y in range(H):
    n = np.ascontiguousarray(normal[y]); c = np.ascontiguousarray(comp[y]); out = np.zeros(W, np.uint32)
    lib.tc_decode_line(n.ctypes.data, c.ctypes.data, W, y, out.ctypes.data)
    dec[y] = out
dec_rgb = np.stack([(dec & 255), (dec >> 8) & 255, (dec >> 16) & 255], axis=2).astype(int)
dd = np.abs(dec_rgb - pic.astype(int))[sl]
mse = float(((dec_rgb - pic.astype(int))[sl] ** 2).mean())
print('decode vs PNG: mean |diff| %.2f  PSNR %.1f dB' % (dd.mean(), 10 * np.log10(255 * 255 / mse)))
Image.fromarray(dec_rgb.astype(np.uint8)).save(os.path.join(here, '..', 'build', 'decoded.png'))
