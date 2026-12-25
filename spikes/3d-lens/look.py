"""Pictures and errors of pld-lens's files: python look.py OUT W H EXACT NAME... [--crop x,y,w,h] [--zoom N] [--sheet FILE] [--ev STOPS] [--block B: means over B x B px first, against the exact picture's grain]
Each NAME against EXACT after the film look: RMS in codes, and OKLab times 100 at the worst hundredth and thousandth."""
import argparse, os, sys
import numpy as np
from PIL import Image, ImageDraw

a = argparse.ArgumentParser(); a.add_argument("out"); a.add_argument("w", type=int); a.add_argument("h", type=int); a.add_argument("exact"); a.add_argument("names", nargs="*")
a.add_argument("--apart", action="store_true", help="the look goes over each of an edge pixel's two pictures, as the engine does; without it over their mean, as over the exact picture here"); a.add_argument("--png"); a.add_argument("--labels"); a.add_argument("--block", type=int, default=1); a.add_argument("--crop"); a.add_argument("--zoom", type=int, default=1); a.add_argument("--sheet"); a.add_argument("--ev", type=float, default=-.263); a.add_argument("--columns", type=int, default=0); a.add_argument("--diff", type=float, default=0); a = a.parse_args()

def film(c):                                                              # the curve of Narkowicz, near enough to the engine's film look for a comparison
    c = np.maximum(c * 2 ** a.ev, 0); return np.clip(c * (2.51 * c + .03) / (c * (2.43 * c + .59) + .14), 0, 1)
def codes(c): return np.where(c <= .0031308, 12.92 * c, 1.055 * np.maximum(c, 1e-9) ** (1 / 2.4) - .055) * 255
def lab(c):
    m = np.cbrt(c @ np.array([[.4122214708, .2119034982, .0883024619], [.5363325363, .6806995451, .2817188376], [.0514459929, .1073969566, .6299787005]]))
    return m @ np.array([[.2104542553, 1.9779984951, .0259040371], [.7936177850, -2.4285922050, .7827717662], [-.0040720468, .4505937099, -.8086757660]])
def read(n):
    c = np.fromfile(f"{a.out}.{n}.f32", np.float32).reshape(a.h, a.w, 4); two = f"{a.out}.{n}.b.f32"
    if os.path.exists(two): b = np.fromfile(two, np.float32).reshape(a.h, a.w, 4); w = c[..., 3:]; c = film(c[..., :3]) * w + film(b[..., :3]) * (1 - w) if a.apart else film(c[..., :3] * w + b[..., :3] * (1 - w))
    else: c = film(c[..., :3])
    if a.block > 1: b = a.block; h, w = a.h // b, a.w // b; c = np.repeat(np.repeat(c[:h * b, :w * b].reshape(h, b, w, b, 3).mean((1, 3)), b, 0), b, 1); c = np.pad(c, ((0, a.h - h * b), (0, a.w - w * b), (0, 0)), "edge")
    return c

e = read(a.exact); shots = [(a.exact, codes(e))]
for n in a.names:
    x = read(n); d = np.linalg.norm(lab(x) - lab(e), axis=-1) * 100; k = codes(x); shots.append((n, k))
    print(f"{n:14s} rms {np.sqrt(np.mean((k - codes(e)) ** 2)):6.2f}   worst 1% {np.quantile(d, .99):6.2f}   0.1% {np.quantile(d, .999):6.2f}   mean {d.mean():.3f}")
if a.png:
    for n, k in shots: Image.fromarray(np.uint8(np.clip(k, 0, 255) + .5)).save(f"{a.png}/{a.out.split('/')[-1]}.{n}.png")
if a.sheet:
    if a.diff: shots = [shots[0]] + [(n + " - exact", np.clip(128 + a.diff * (k - shots[0][1]), 0, 255)) for n, k in shots[1:]]
    x, y, w, h = map(int, a.crop.split(",")) if a.crop else (0, 0, a.w, a.h); cols = a.columns or len(shots); rows = -(-len(shots) // cols); s = Image.new("RGB", (cols * w * a.zoom, rows * (h * a.zoom + 16)))
    if a.labels: shots = [(l.replace("_", " "), k) for l, (n, k) in zip(a.labels.split(","), shots)]
    for i, (n, k) in enumerate(shots):
        t = Image.fromarray(np.uint8(k[y:y + h, x:x + w] + .5)).resize((w * a.zoom, h * a.zoom), 0); at = (i % cols * w * a.zoom, i // cols * (h * a.zoom + 16)); s.paste(t, (at[0], at[1] + 16)); ImageDraw.Draw(s).text((at[0] + 4, at[1] + 2), n, fill=(255, 255, 255))
    s.save(a.sheet, quality=93)
