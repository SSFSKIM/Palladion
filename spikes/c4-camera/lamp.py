"""Shot 2, the scholar by his lamp, for what the finish and the light above white do in the dark.
  lamp.py OUT [--frames ...] [--jobs N]      draws it without its painted glow and finish, as light, and shows it four ways:
  bare (cut off at white, as today), finish (light above white, then what a lens and film spread), hdr (the same for a bright screen), painted (its author's own finish)"""
import os, sys
for k in ("OMP_NUM_THREADS", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS", "NUMBA_NUM_THREADS"): os.environ.setdefault(k, "1")
import argparse, multiprocessing as mp, time
from pathlib import Path
import numpy as np
SRC = Path.home()/"cin2d/s2/src"; sys.path.append(str(SRC))
import s2_scholar as S
from lens import Finish, finish, dec, enc, screen
def pq(light):
    M = np.array([[.627404, .329283, .043313], [.069097, .919540, .011362], [.016391, .088013, .895595]], np.float32)
    y = np.clip(np.maximum(light, 0) @ M.T*203/10000, 0, 1)**.1593017578125
    return ((.8359375 + 18.8515625*y)/(1 + 18.6875*y))**78.84375
FLAME = 9.0      # a painted flame stops at about 8 times white; a real one is far brighter than the wall beside it
LOOK = dict(bloom=.27, bloom_from=.8, halation=.14, grain=.008, contrast=1.04, saturation=1.04)
def png(x, p):
    from PIL import Image
    e = np.clip(enc(x), 0, 1)*255 + np.random.default_rng(1).random(x.shape[:2] + (1,), np.float32); p.parent.mkdir(parents=True, exist_ok=True); Image.fromarray(np.clip(e, 0, 255).astype(np.uint8)).save(p, compress_level=1)
def one(a):
    n, out, hdr = a; t = time.time(); raw = S.frame(n, "no-air", 1.0, stage="raw").astype(np.float32); light = np.maximum(dec(raw), 0).astype(np.float32); light = np.where(light > 1, 1 + (light - 1)*FLAME, light).astype(np.float32); d = time.time() - t
    png(np.clip(light, 0, 1), out/"bare"/f"{n:04d}.png"); png(finish(light, Finish(**LOOK), n), out/"finish"/f"{n:04d}.png")
    if hdr:
        (out/"hdr").mkdir(exist_ok=True); np.ascontiguousarray((pq(finish(light, Finish(**LOOK, peak=1000/203), n))*65535 + .5).astype("<u2")).tofile(out/"hdr"/f"{n:04d}.rgb48")
    return n, round(d, 1), round(time.time() - t - d, 1), float(light.max()), float((light.max(-1) > 1).mean())
if __name__ == "__main__":
    p = argparse.ArgumentParser(); p.add_argument("out"); p.add_argument("--frames"); p.add_argument("--jobs", type=int, default=20); p.add_argument("--hdr", action="store_true"); a = p.parse_args()
    ns = [int(x) for x in a.frames.split(",")] if a.frames else range(S.N); S.warm()
    with mp.get_context("fork").Pool(a.jobs) as pool:
        r = list(pool.imap_unordered(one, [(n, Path(a.out), a.hdr) for n in ns]))
    print(sorted(r)[:: max(len(r)//8, 1)])
