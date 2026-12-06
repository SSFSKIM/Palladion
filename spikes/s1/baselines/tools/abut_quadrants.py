#!/usr/bin/env python3
"""Per-quadrant conflation bleed on F-abut-white: inside each quadrant's box, over pixels the
reference renders fully white (all channels >= 254.5) eroded by 1 px, the code-value deficit
255*(ref - cand) of the candidate: max, 99.9th / 99th percentile, and pixel counts >= 1 and >= 3.
usage: abut_quadrants.py REF.f32 CAND.f32 SCALE"""
import json, sys
import numpy as np

ref, cand, s = sys.argv[1], sys.argv[2], int(sys.argv[3])
w, h = 1920 * s, 1080 * s
R = np.fromfile(ref, '<f4').reshape(h, w, 4)[..., :3]
C = np.fromfile(cand, '<f4').reshape(h, w, 4)[..., :3]
full = (R >= 254.5 / 255).all(axis=2)
er = full.copy()
for dy in (-1, 0, 1):
    for dx in (-1, 0, 1):
        er &= np.roll(np.roll(full, dy, 0), dx, 1)
deficit = np.round((R - C) * 255).max(axis=2)
# quadrant boxes in units (frame 0 layout; frames 1-3 move by < 1.13x about the centre: boxes padded)
boxes = {'a_wedges': (230, 20, 730, 520), 'b_mesh': (1000, 30, 1880, 510), 'c_bands': (40, 560, 920, 1055),
         'd_voronoi': (1000, 570, 1880, 1050)}
out = {}
for name, (x0, y0, x1, y1) in boxes.items():
    m = np.zeros_like(er)
    m[y0 * s:y1 * s, x0 * s:x1 * s] = True
    m &= er
    d = deficit[m]
    out[name] = {'interior_px': int(m.sum()), 'max': float(d.max()), 'p999': float(np.percentile(d, 99.9)),
                 'p99': float(np.percentile(d, 99)), 'n_ge1': int((d >= 1).sum()), 'n_ge3': int((d >= 3).sum())}
d = deficit[er]
out['all'] = {'interior_px': int(er.sum()), 'max': float(d.max()), 'p999': float(np.percentile(d, 99.9)),
              'p99': float(np.percentile(d, 99)), 'n_ge1': int((d >= 1).sum()), 'n_ge3': int((d >= 3).sum())}
print(json.dumps(out))
