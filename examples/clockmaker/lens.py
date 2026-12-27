"""Whether a soft layer may be lit after it is softened: the disc's mean of drawing times light, against the drawing's mean times the light's, on the floor of
the room (lens.py PARTS), in codes of 255 as shown. And the light as it is without the disc, for comparison."""
import subprocess
import sys
from pathlib import Path

import numpy as np

sys.argv, parts = sys.argv[:1], Path(sys.argv[1])
raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(parts / "floor.k.png"), "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], check=True, capture_output=True).stdout
share = {n: np.load(next(parts.glob(f"share floor {n} *.npy")))[0] for n in ("lamp", "moon")}
h, w = share["lamp"].shape
c = np.frombuffer(raw, np.uint8).reshape(h, w, 3) / 255
c = np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)
light = np.array((.02, .032, .085)) + np.array((.45, .24, .09)) * share["lamp"][..., None] + np.array((.2, .45, .95)) * share["moon"][..., None]
code = lambda x: 255 * np.where(x <= .0031308, x * 12.92, 1.055 * np.maximum(x, 1e-9) ** (1 / 2.4) - .055)


def disc(a, d):
    n = [2 ** int(np.ceil(np.log2(s + d + 2))) for s in a.shape[:2]]
    y, x = np.mgrid[0:n[0], 0:n[1]]
    y, x = np.minimum(y, n[0] - y), np.minimum(x, n[1] - x)
    k = np.clip(d / 2 + .5 - np.hypot(x, y), 0, 1)
    f = np.fft.rfft2(k / k.sum())
    return np.stack([np.fft.irfft2(np.fft.rfft2(a[..., i], n) * f, n)[:a.shape[0], :a.shape[1]] for i in range(a.shape[2])], 2)


for d in (4, 9, 17, 34):
    e = d + 2
    true, apart, bare = disc(c * light, d), disc(c, d) * disc(light, d), disc(c, d) * light
    for name, x in (("softened each", apart), ("light not softened", bare)):
        off = np.abs(code(x) - code(true)).max(2)[e:-e, e:-e]
        print(f"disc of {d:2d} cells, {name:18s}: mean {off.mean():.2f}, 99.9% {np.percentile(off, 99.9):.1f}, worst {off.max():.1f}", flush=True)
