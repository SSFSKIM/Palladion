"""go_truth.py SCENE[,SCENE] [WIDTH HEIGHT SAMPLES SECONDS]: exact pictures into out/, as light in truth-NAME.npz"""
import sys

import numpy as np

import scenes
from card import OUT, Card, save, shown

w, h, n, sec = (int(x) for x in (sys.argv[2:6] + ["960", "540", "64", "60"][len(sys.argv) - 2:]))
for name in sys.argv[1].split(","):
    c = Card(scenes.make(name)).structure()
    print(name, c.strands, "strands", flush=True)
    a, done = c.truth(w, h, n, sec)
    OUT.mkdir(parents=True, exist_ok=True)
    np.savez(OUT / f"truth-{name}-{h}.npz", light=a.astype(np.float32), samples=done)
    lit = a[..., :3][a[..., 3] > .5]
    e = .35 / max(np.percentile(lit.mean(-1), 80), 1e-9)
    print("exposure", e)
    save(f"truth-{name}-{h}", shown(a, e))
