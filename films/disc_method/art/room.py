"""The workshop out of focus: a window on the left, shelves with pots on the wall. Drawn as light, then blurred like a lens."""
import numpy as np
import struct, sys, zlib

W, H = 1600, 900
rng = np.random.default_rng(3)
y, x = np.mgrid[0:H, 0:W]
u, v = x / W, 1 - y / H
lin = np.zeros((H, W, 3))
near = np.exp(-((u - .05) ** 2 / .16 + (v - .62) ** 2 / .5))
lin += np.array([.070, .046, .031])[None, None] * (.18 + 1.25 * near[..., None])
def rect(x0, x1, v0, v1, c):
    m = (u > x0) & (u < x1) & (v > v0) & (v < v1)
    lin[m] = np.asarray(c) * (.35 + 1.1 * near[m])[:, None]
for v0 in (.50, .74):
    rect(.52, 1.02, v0 - .018, v0, (.10, .055, .028))
    at = .55
    while at < .99:
        w, h = rng.uniform(.028, .055), rng.uniform(.07, .17)
        c = [(.30, .13, .06), (.34, .27, .19), (.13, .19, .17), (.22, .09, .05)][rng.integers(4)]
        m = (((u - at - w / 2) / (w / 2)) ** 2 + np.abs((v - v0 - h / 2) / (h / 2)) ** 3.2) < 1
        lin[m] = np.asarray(c) * (.55 + .9 * near[m] + .5 * np.clip((at + w / 2 - u[m]) / w, -.5, .5))[:, None]
        at += w + rng.uniform(.006, .03)
for i in range(2):
    for j in range(3):
        m = (u > .035 + i * .085) & (u < .112 + i * .085) & (v > .36 + j * .19) & (v < .535 + j * .19)
        lin[m] = np.array([1.5, 1.42, 1.25]) * (.7 + .3 * j / 2)
# a lens's blur: a disc, by the Fourier transform
r = 26
d = np.hypot(np.minimum(x, W - x), np.minimum(y, H - y))
disc = np.clip(r + .5 - d, 0, 1); disc /= disc.sum()
pad = lin
F = np.fft.rfft2(disc)
out = np.stack([np.fft.irfft2(np.fft.rfft2(pad[..., k]) * F, s=(H, W)) for k in range(3)], -1)
out = np.clip(out, 0, 1)
enc = np.where(out <= .0031308, 12.92 * out, 1.055 * out ** (1 / 2.4) - .055)
rgb = (enc * 255 + rng.uniform(0, 1, enc.shape)).clip(0, 255).astype(np.uint8)
raw = np.concatenate([np.zeros((H, 1), np.uint8), rgb.reshape(H, -1)], 1).tobytes()
def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
with open(sys.argv[sys.argv.index("--out") + 1] + "/room.png", "wb") as f:
    f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))
