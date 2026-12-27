"""strands_of.py SCENE OUT: a scene's strands as pld-strands-body reads them, with the way out of the ground at each root"""
import sys

import numpy as np
from scipy.spatial import cKDTree

import scenes

z = scenes.make(sys.argv[1])
p, r = z["p"], z["r"]
s, n = p.shape[:2]
back = np.linalg.inv(scenes.TO2020).T
t = np.linspace(0, 1, n)[None, :, None]
colour = (z["root"][:, None] * (1 - t) + z["tip"][:, None] * t) @ back
ground = None
if len(z["f"]):
    a, b, c = (z["v"][z["f"][:, i]].astype(float) for i in range(3))
    normal = np.cross(b - a, c - a)
    normal /= np.maximum(np.linalg.norm(normal, axis=1, keepdims=True), 1e-20)
    near = cKDTree((a + b + c) / 3).query(p[:, 0], k=1)[1]
    out = normal[near]
    lean = ((p[:, 1] - p[:, 0]) * out).sum(1)
    if (lean < 0).mean() > .5:  # the mesh is wound the other way about
        out = -out
    ground = np.zeros_like(p)
    ground[:, 0] = out * 10
with open(sys.argv[2], "wb") as f:
    np.array([s, n, ground is not None], np.uint32).tofile(f)
    np.array([z["roughness"], z.get("specular", 1.), z["tilt"]], np.float32).tofile(f)
    for x in [p, 2 * r, colour] + ([ground] if ground is not None else []):
        np.ascontiguousarray(x, np.float32).tofile(f)
print(sys.argv[1], s, n, "saved")
