"""The last steps anew for what is painted already, on the processor: python3 again.py <name> ...   its colours, relief and eyes, from its pictures; `--form`: its form calmed too."""
import json
import sys
from pathlib import Path

import numpy as np

from glbs import calmed, normals_of
from repaint import bare

names = [n for n in sys.argv[1:] if n != "--form"]
for n in names:
    f = Path(__file__).resolve().parent / "made" / n
    if "--form" in sys.argv:
        d = dict(np.load(f / "thing.npz"))
        _, first, back = np.unique(np.round(d["points"] * 1e5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
        back = back.reshape(-1)
        whole = back[d["faces"]]
        whole = whole[(whole[:, 0] != whole[:, 1]) & (whole[:, 1] != whole[:, 2]) & (whole[:, 2] != whole[:, 0])]
        one = calmed(d["points"][first], whole, 0 if json.loads((f / "words.json").read_text()).get("gloss") == "polished" else 2.5)
        print(n, "calmed by at most", np.linalg.norm(one - d["points"][first], axis=1).max().round(4))
        np.savez(f / "thing.npz", **d | dict(points=one[back], normals=normals_of(one, whole)[back]))
    bare(f, None, 2048)
