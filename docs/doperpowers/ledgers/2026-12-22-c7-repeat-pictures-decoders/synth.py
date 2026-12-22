"""Synthetic clip: moving text and shapes. frame(id) is a pure function of id; a 12-bit code strip names the id."""
import numpy as np
from PIL import Image, ImageDraw, ImageFont
W, H = 1920, 1080
_f = {}
def font(s):
    if s not in _f: _f[s] = ImageFont.truetype("/System/Library/Fonts/Helvetica.ttc", s)
    return _f[s]
_bg = None
def bg():
    global _bg
    if _bg is None:
        y, x = np.mgrid[0:H, 0:W]
        r = 18 + 30 * x / W; g = 22 + 20 * y / H; b = 48 + 50 * (x + y) / (W + H)
        _bg = np.stack([r, g, b], -1).round().astype(np.uint8)
    return _bg
def frame(i):
    im = Image.fromarray(bg().copy()); d = ImageDraw.Draw(im, "RGBA")
    t = i / 60
    for k in range(9):
        a = t * (0.6 + 0.13 * k) + k * 0.7
        cx = 960 + (330 + 45 * k) * np.cos(a); cy = 520 + (180 + 25 * k) * np.sin(a * 1.1); r = 30 + 9 * k
        col = [(88, 196, 221), (131, 193, 103), (252, 98, 85), (255, 255, 0), (154, 114, 172)][k % 5] + (200,)
        (d.ellipse if k % 2 else d.rectangle)([cx - r, cy - r, cx + r, cy + r], fill=col, outline=(255, 255, 255, 255), width=3)
    pts = [(x, 560 + 160 * np.sin(x / 140 + t * 2.5)) for x in range(0, W, 6)]
    d.line(pts, fill=(255, 255, 255, 230), width=4)
    d.text((120 + 7 * (i % 170), 120), "The area between two curves", font=font(64), fill=(255, 255, 255, 255))
    d.text((180, 860 - (i % 90)), "f(x) = sin x + x/2,  step %d" % i, font=font(44), fill=(255, 220, 120, 255))
    # code strip: 12 bits, 64 px squares, bottom left, framed by a white and a black guard
    d.rectangle([0, H - 80, 64 * 14 + 16, H], fill=(0, 0, 0, 255))
    bits = [1, 0] + [(i >> (11 - b)) & 1 for b in range(12)]
    for b, v in enumerate(bits):
        d.rectangle([8 + 64 * b, H - 72, 8 + 64 * b + 63, H - 9], fill=(230, 230, 230, 255) if v else (25, 25, 25, 255))
    return np.asarray(im.convert("RGB"))

