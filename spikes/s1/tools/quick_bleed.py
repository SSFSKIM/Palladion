#!/usr/bin/env python3
"""Quick conflation-bleed check on F-abut-white renders (frame 0 geometry): pixels at least 2 px
inside a quadrant's union outline must read 255. usage: quick_bleed.py sidecar.json img.f32 [w h]"""
import json, sys, numpy as np
from matplotlib.path import Path
from scipy.ndimage import binary_erosion
d = json.load(open(sys.argv[1])); w, h = (int(sys.argv[3]), int(sys.argv[4])) if len(sys.argv) > 4 else (1920, 1080)
s = w / 1920
a = np.fromfile(sys.argv[2], dtype=np.float32).reshape(h, w, 4)
v = np.round(a[..., :3] * 255).min(-1)
worst, nbad, ntot = 255, 0, 0
for q in d['quadrants']:
    pts = np.array(q['union_outline']['points']).reshape(-1, 2) * s
    path = Path(pts)
    x0, y0 = np.floor(pts.min(0)).astype(int); x1, y1 = np.ceil(pts.max(0)).astype(int)
    ys, xs = np.mgrid[y0:y1, x0:x1]
    inside = path.contains_points(np.c_[(xs + 0.5).ravel(), (ys + 0.5).ravel()]).reshape(xs.shape)
    inside = binary_erosion(inside, iterations=2)
    vv = v[y0:y1, x0:x1][inside]
    worst = min(worst, vv.min()); nbad += int((vv < 255).sum()); ntot += vv.size
print(json.dumps({"interior_px": ntot, "interior_min_code": float(worst), "interior_px_below_255": nbad}))
