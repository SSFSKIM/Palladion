"""What the light of the room asks for as the engine would ask it: at the corners of the frame's 8 x 8 tiles, each layer by itself, and at the pixels of
the tiles that those can't answer for. By the exact shares that light.py left beside the drawings (count.py PARTS [1920x1080])."""
import json
import math
import sys
from pathlib import Path

import numpy as np

parts = Path(sys.argv[1])
W, H = map(int, (sys.argv[2] if len(sys.argv) > 2 else "1920x1080").split("x"))
said = json.loads((parts / "parts.json").read_text())
eye = np.array((.31, 1.5 - .06, .675))  # half way of travel(1.35, aside=.62, up=-.12), at 4 s
K = H / 2 / math.tan(math.radians(24))


def at(name, px, py):
    """The place (u, v) of a layer's drawing at a pixel, and whether it is there."""
    d = np.stack(((px - W / 2) / K, (H / 2 - py) / K, np.ones_like(px)), -1)
    kind, *p = said[name]["plane"]
    axis = {"floor": 1, "side": 0, "card": 2}[kind]
    n = d[..., axis]
    t = ((p[2] if kind == "card" else p[0]) - eye[axis]) / np.where(abs(n) < 1e-9, 1e-9, n)
    q = eye + d * t[..., None]
    u, v = (q[..., 0], q[..., 2]) if kind == "floor" else (q[..., 2], q[..., 1]) if kind == "side" else (q[..., 0] - p[0], q[..., 1] - p[1])
    l, r, b, top = said[name]["box"]
    return u, v, (t > .05) & (u > l) & (u < r) & (v > b) & (v < top)


def read(a, name, u, v):
    l, r, b, top = said[name]["box"]
    h, w = a.shape
    x, y = np.clip((u - l) / (r - l) * w - .5, 0, w - 1.001), np.clip((top - v) / (top - b) * h - .5, 0, h - 1.001)
    i, j = x.astype(int), y.astype(int)
    f, g = x - i, y - j
    return (a[j, i] * (1 - f) + a[j, i + 1] * f) * (1 - g) + (a[j + 1, i] * (1 - f) + a[j + 1, i + 1] * f) * g


def mean(a, name, px, py, offsets):
    return sum(read(a, name, *at(name, px + ox, py + oy)[:2]) for ox in offsets for oy in offsets) / len(offsets) ** 2


rows, cols = H // 8, W // 8
py, px = np.mgrid[0:rows * 8, 0:cols * 8] + .5
cy, cx = np.mgrid[0:rows + 1, 0:cols + 1] * 8.0
f = (np.arange(8) + .5) / 8
total = np.zeros(4)
for name in said:
    there = at(name, px, py)[2]
    if not there.any():
        continue
    tiles = there.reshape(rows, 8, cols, 8)
    tiled = tiles.any((1, 3))
    asked = np.zeros((rows + 1, cols + 1), bool)
    for a in (0, 1):
        for b in (0, 1):
            asked[a:a + rows, b:b + cols] |= tiled
    line, row = f"{name:12s} screens {there.mean():.2f} corners {asked.sum():6d}", [there.mean(), asked.sum()]
    for lamp in ("lamp", "moon"):
        share = np.load(parts / f"share {name} {lamp} {dict(lamp=.03, moon=.006)[lamp]}.npy")[0]
        whole = mean(share, name, px, py, (-.25, .25)).reshape(rows, 8, cols, 8)  # what a pixel sees is the mean over it
        c = mean(share, name, cx, cy, (-3, -1, 1, 3))
        a, b, d, e = c[:-1, :-1], c[:-1, 1:], c[1:, :-1], c[1:, 1:]
        s, t = f[None, :, None, None], f[None, None, None, :]
        w = lambda m: m[:, None, :, None]
        lin = (w(a) * (1 - s) + w(d) * s) * (1 - t) + (w(b) * (1 - s) + w(e) * s) * t
        four = np.stack((a, b, d, e))
        apart = tiled & (four.max(0) - four.min(0) > .25)
        off = np.where(tiles & ~w(apart), abs(lin - whole), 0)
        row.append(apart.sum() * 64)
        line += f" | {lamp}: pixels {apart.sum() * 64:7d} worst {off.max():.2f} share off by .04: {(off > .04).mean() * 100:.3f}%"
    print(line, flush=True)
    total += row
print("all: screens %.2f corners %d pixels of the lamp %d, of the moon %d" % tuple(total))
