#!/usr/bin/env python3
"""Interim comparison of two .f32 frames (float RGBA premultiplied, w*h*4) until the reference
agent's `compare` tool exists: PSNR over RGB (peak 1.0), max abs difference in 8-bit code values,
and the location of the worst pixel. Usage: f32cmp.py A.f32 B.f32 WIDTH HEIGHT"""
import sys
import numpy as np

a = np.fromfile(sys.argv[1], dtype='<f4')
b = np.fromfile(sys.argv[2], dtype='<f4')
w, h = int(sys.argv[3]), int(sys.argv[4])
a = a.reshape(h, w, 4); b = b.reshape(h, w, 4)
d = (a[..., :3] - b[..., :3]).astype(np.float64)
mse = float(np.mean(d * d))
psnr = float('inf') if mse == 0 else 10 * np.log10(1.0 / mse)
ad = np.abs(d).max(axis=2)
y, x = np.unravel_index(np.argmax(ad), ad.shape)
print('psnr_rgb %.2f dB  max_code_diff %.1f at (%d,%d)  pixels>2codes %d' % (psnr, ad.max() * 255, x, y, int((ad * 255 > 2).sum())))
