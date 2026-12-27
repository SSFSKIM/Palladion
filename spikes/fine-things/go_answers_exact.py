"""go_answers_exact.py SCENE FILE SECONDS: the answers that engine.strands.body has found (pld-strands-body STRANDS to FILE), a way of each cell, beside exact ones
by paths. SCENE: as scenes.make has it, or NAME.free: white strands alone, over nothing."""
import sys
import time

import numpy as np

import scenes
from body import ways
from card import Card, buf, kernel, room

name, _, how = sys.argv[1].partition(".")
z = scenes.make(name)
if how == "free":
    z["v"], z["f"] = np.zeros((0, 3), np.float32), np.zeros((0, 3), np.uint32)
    z["root"][:] = z["tip"][:] = 1
z["skin"] = z["root"].mean(0)  # as the engine has it: a root's colour
z["lamps"], z["sky"], z["exposure"] = [], np.zeros((3, 3)), 1.
raw = np.fromfile(sys.argv[2], np.float32)
a = raw[1:].reshape(-1, 6 + 48 * 4)
a = a[(a[:, 4] < .01) & (a[:, 5] > 1e-3)]  # cells with strands in them and nothing solid in them or beside them
n = len(a)
way = np.random.default_rng(1).integers(0, 48, n)
told = a[:, 6:].reshape(n, 48, 4)[np.arange(n), way]
c = Card(z).structure()
at, way_ = buf(a[:, :4], 16), buf(ways(48)[way], 16)
k, begun, halves = kernel("answers_exact.slang", "csAnswer"), time.time(), []
per, seed = 1, 0
for half in range(2):
    sum_, done, start = room(n, 16), 0, time.time()
    while time.time() - start < float(sys.argv[3]) / 2 and done < 1 << 14:
        t = time.time()
        c.run(k, (n,), dict(lamps=1, rows=n, row=0, samples=per, seed=seed), gSum=sum_, gAt=at, gFromWay=way_)
        seed, done = seed + 1, done + per
        per = min(max(1, int(per * min(.06 / (time.time() - t), 2))), 256)
    halves.append(sum_.to_numpy().view(np.float32).reshape(n, 4) / done)
    print(f"{sys.argv[1]}: {n} cells, {done} paths each in {time.time() - start:.1f} s", flush=True)
exact, noise = (halves[0] + halves[1]) / 2, (halves[0] - halves[1]) / 2
for i, what in enumerate(("red", "green", "blue", "the light itself")):
    x, y = exact[:, i], told[:, i]
    off, by = y - x, x.mean()
    rms = np.sqrt(max((off ** 2).mean() - (noise[:, i] ** 2).mean(), 0))
    print(f"  {what}: exact mean {by:.4f}, engine's {y.mean():.4f} ({100 * (y.mean() / by - 1):+.1f}%); a cell and way apart by {100 * rms / by:.1f}% of that rms "
          f"(they vary by {100 * x.std() / by:.0f}%, the exact one's noise {100 * noise[:, i].std() / by:.1f}%); correlation {np.corrcoef(x, y)[0, 1]:.4f}", flush=True)
