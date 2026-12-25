"""score.py OUT WxH EXACT NAME...: films beside OUT/EXACT, only where something clear shows (its .share), in codes of 255. rms; b4: what is left when blocks of 4 x 4 are averaged; mean: too light or too dark;
share: of blocks more than 8 codes off; worst: the worst 90 x 90 place of b4, any frame; t: b4 of the error's change from frame to frame."""
import sys
from pathlib import Path
import numpy as np
out, size, exact, *names = sys.argv[1:]; w, h = map(int, size.split("x")); out = Path(out)
def blocks(d, k):
    H, W = d.shape[1]//k*k, d.shape[2]//k*k; return d[:, :H, :W].reshape(d.shape[0], H//k, k, W//k, k, -1).mean((2, 4))
print(f"{'':28}{'rms':>7}{'b4':>7}{'mean':>7}{'>8':>7}{'worst':>7}{'t':>7}  at")
for n in names:
    f = sorted((p.stem for p in (out/n).glob("*.f32") if (out/exact/p.name).exists()), key=int)
    if not f: print(n, "no frames"); continue
    read = lambda d: np.clip(np.stack([np.fromfile(out/d/f"{x}.f32", np.float32).reshape(h, w, 3) for x in f]), 0, 1)*255
    share = np.stack([np.fromfile(out/exact/f"{x}.share", np.float32).reshape(h, w, 1) for x in f]); d = read(n)-read(exact); on = share[..., 0] > .5
    b, s = blocks(d, 4), blocks(share, 4)[..., 0] > .5; H, W = b.shape[1]//22*22, b.shape[2]//22*22
    r = lambda x: float(np.sqrt((x**2).mean())) if x.size else 0.
    places = np.sqrt((b[:, :H, :W]**2).reshape(len(f), H//22, 22, W//22, 22, 3).mean((2, 4, 5))); q = np.unravel_index(places.argmax(), places.shape); both = s[1:] & s[:-1]
    print(f"{n:28}{r(d[on]):7.2f}{r(b[s]):7.2f}{d[on].mean():7.2f}{100*(np.abs(b).max(-1)[s] > 8).mean():6.1f}%{places.max():7.2f}{r((b[1:]-b[:-1])[both]) if len(f) > 1 else 0:7.2f}  {f[q[0]]} {q[2]*88},{q[1]*88}")
