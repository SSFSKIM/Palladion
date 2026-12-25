"""The tree of a file's bones as text: number, place, how much of the surface each moves."""
import sys
import numpy as np
import glb
from bones import skeleton
for f in sys.argv[1:]:
    g = glb.Glb(f); n, p, at = skeleton(g); at = at[:, [0, 2, 1]] * (1, -1, 1)
    a = g.json["meshes"][0]["primitives"][0]["attributes"]; J, W = g.array(a["JOINTS_0"]).astype(int), g.array(a["WEIGHTS_0"]).astype(float)
    m = np.bincount(J.ravel(), W.ravel(), len(n)) / len(J)
    print(f)
    def show(i, d):
        print("  " * d + f"{i} {n[i]} ({at[i][0]:.2f}, {at[i][1]:.2f}, {at[i][2]:.2f}) {m[i]:.4f}")
        kids = [c for c, q in enumerate(p) if q == i]
        for c in kids: show(c, d + (len(kids) > 1))
    [show(i, 0) for i, q in enumerate(p) if q < 0]
