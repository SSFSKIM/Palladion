"""go_truth.py SCENE[,SCENE] [HEIGHT SAMPLES SECONDS MODES]: exact pictures as light in truth-NAME-HEIGHT-MODE.npz. Modes: all; of what strands
show alone, their whole light (strands), what lamps bring them first (first), and that with one or two rounds more (second, third)."""
import sys

import numpy as np

import scenes
from card import OUT, Card, save, shown

h, n, sec = (int(x) for x in (sys.argv[2:5] + ["540", "64", "60"][len(sys.argv) - 2:]))
modes = sys.argv[5].split(",") if len(sys.argv) > 5 else ["all"]
OUT.mkdir(parents=True, exist_ok=True)
for name in sys.argv[1].split(","):
    c = Card(scenes.make(name)).structure()
    w = scenes.width(name, h)
    for mode in modes:
        g = dict(all={}, strands=dict(part=4), first=dict(part=5, most=0), second=dict(part=5, most=1), third=dict(part=5, most=2))[mode]
        a, done = c.truth(w, h, n, sec, **g)
        np.savez(OUT / f"truth-{name}-{h}-{mode}.npz", light=a.astype(np.float32), samples=done)
        if mode in ("all", "strands"):
            save(f"truth-{name}-{h}-{mode}", shown(a, scenes.expose(a)))
