"""Where on every stood mesh a place of the picture lies, a face or an eye, so that the close view looks at the same thing on all of them.   python3 aim.py st/a.glb ..."""
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, next(str(p) for p in (Path(__file__).resolve().parent / "gen", Path(__file__).resolve().parent.parent / "people/generate") if p.exists()))
import glb  # noqa: E402

MARKS = {"rabbit": (.465, .35), "strawberry": (.52, .5), "statue": (.46, .42), "astronaut": (.51, .2), "astronaut-close": (.5, .5), "cacao": (.62, .44), "crab": (.28, .49), "diver": (.5, .42), "bear": (.585, .33)}
for f in map(Path, sys.argv[1:]):
    s = next(k for k in sorted(MARKS, key=len, reverse=True) if f.stem.startswith(k))
    P = glb.Glb(f).mesh()[0]
    t = json.loads(f.with_suffix(".json").read_text())
    u = np.radians(t.get("eye_above") or 0)
    V = P @ np.array([[1, 0, 0], [0, np.cos(u), -np.sin(u)], [0, np.sin(u), np.cos(u)]]).T
    on = np.asarray(Image.open(f"cut/{s}.png").convert("L")) > 127
    j, i = np.nonzero(on)
    x = (MARKS[s][0] * on.shape[1] - i.min()) / (i.max() + 1 - i.min())
    y = (MARKS[s][1] * on.shape[0] - j.min()) / (j.max() + 1 - j.min())
    lo, hi = V.min(0), V.max(0)
    at = np.array([lo[0] + x * (hi[0] - lo[0]), hi[1] - y * (hi[1] - lo[1])])
    near = np.linalg.norm(V[:, :2] - at, axis=1) < .02
    z = V[near, 2]
    k = np.flatnonzero(near)[z > z.max() - .05]
    p = P[k].mean(0)
    f.with_suffix(".aim.json").write_text(json.dumps([round(float(v), 4) for v in (p[0], -p[2], p[1])]))
    print(f.stem, f.with_suffix(".aim.json").read_text())
