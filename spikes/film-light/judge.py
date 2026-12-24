"""judge.py W H OUT NAME...: OUT/NAME/*.f32 beside OUT/ref/*.f32, in codes of 255 (AGAINST=NAME: beside OUT/NAME). rms; b4, b16: what is left when blocks of 4 and 16 are averaged (blotches);
d: only where the exact picture is under 40 codes; t: the change of the error from frame to frame, in blocks of 4; d mean: the mean of the error there; worst: the worst 90 x 90 place of b4, any frame."""
import os, sys
from pathlib import Path
import numpy as np
w, h = int(sys.argv[1]), int(sys.argv[2]); out = Path(sys.argv[3])
def blocks(d, k):
    n, H, W = d.shape[0], d.shape[1]//k*k, d.shape[2]//k*k
    return d[:, :H, :W].reshape(n, H//k, k, W//k, k, 3).mean((2, 4))
r = lambda x: float(np.sqrt((x**2).mean())) if x.size else 0.
print(f"{'':28}{'rms':>7}{'p99':>7}{'b4':>7}{'b16':>7}{'d rms':>7}{'d b4':>7}{'d b16':>7}{'d mean':>7}{'t b4':>7}{'worst':>7}")
for name in sys.argv[4:]:
    base = os.environ.get("AGAINST", "ref"); files = sorted(p.name for p in (out/name).glob("*.f32") if (out/base/p.name).exists())
    read = lambda d: np.stack([np.fromfile(out/d/f, np.float32).reshape(h, w, 3) for f in files])*255
    ref = read(os.environ.get("AGAINST", "ref")); d = np.clip(read(name), 0, 255)-np.clip(ref, 0, 255)
    dark = (ref.max(-1, keepdims=True) < 40).repeat(3, -1)
    b4, b16 = blocks(d, 4), blocks(d, 16)
    s4, s16 = blocks(dark.astype(np.float32), 4) == 1, blocks(dark.astype(np.float32), 16) == 1
    t = r(b4[1:]-b4[:-1]) if len(files) > 1 else 0
    T = 22  # 90 pixels
    H, W = b4.shape[1]//T*T, b4.shape[2]//T*T
    places = np.sqrt((b4[:, :H, :W]**2).reshape(len(files), H//T, T, W//T, T, 3).mean((2, 4, 5))); worst = places.max()
    f, y, x = np.unravel_index(places.argmax(), places.shape)
    print(f"{name:28}{r(d):7.2f}{np.quantile(np.abs(d), .99):7.2f}{r(b4):7.2f}{r(b16):7.2f}{r(d[dark]):7.2f}{r(b4[s4]):7.2f}{r(b16[s16]):7.2f}{d[dark].mean():7.2f}{t:7.2f}{worst:7.2f}  {files[f][:-4]} @{x*88},{y*88},88,88")
