"""go_fields.py SCENE.LAMP ACROSS: what the cells hold for a lamp where strands are seen, as eight pictures"""
import sys

import numpy as np

import scenes
from body import Body
from card import OUT, Card, kernel, room, save

name, across, h = sys.argv[1], int(sys.argv[2]), 540
z = scenes.make(name)
c = Card(z).structure()
b, w, k = Body.nested(c, across), scenes.width(name, h), kernel("seen.slang", "csFields")
out = []
for part in range(8):
    s = room(w * h, 16)
    for n in range(4):
        for r in range(0, h, 64):
            c.run(k, (w, 64), dict(width=w, height=h, rows=64, row=r, seed=n, part=part), gSum=s, **b.have)
    a = s.to_numpy().view(np.float32).reshape(h, w, 4)
    v = a[..., :3] / 4
    if part == 1:
        v = v / max(np.percentile(v[a[..., 3] > 2], 97), 1e-9)
    out.append(v)
save(f"fields-{name}", (np.clip(np.concatenate([np.concatenate(out[:4], 1), np.concatenate(out[4:], 1)], 0), 0, 1) ** (1 / 2.2) * 255).astype(np.uint8))
