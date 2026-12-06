#!/usr/bin/env python3
"""Worst-case coverage error of the per-pixel sample patterns for a single straight edge.
For every edge direction theta (0.01 deg steps) and every offset, |sample fraction - exact area| of
the half-plane inside the unit pixel; the sup over offsets is attained at a sample crossing."""
import json, math, os, sys
import numpy as np
P = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'common', 'samples.json')))

def area_halfplane(nx, ny, c):
    """Exact area of {p in [0,1]^2 : nx*px + ny*py < c}, vectorised over c (numerical clip)."""
    # integrate along the axis with the larger normal component for stability
    # use polygon clipping of the unit square
    out = np.empty_like(c)
    sq = [(0, 0), (1, 0), (1, 1), (0, 1)]
    for i, cc in enumerate(c):
        poly = []
        for k in range(4):
            a, b = sq[k], sq[(k + 1) % 4]
            fa, fb = nx * a[0] + ny * a[1] - cc, nx * b[0] + ny * b[1] - cc
            if fa < 0: poly.append(a)
            if (fa < 0) != (fb < 0):
                t = fa / (fa - fb); poly.append((a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1])))
        s = 0.0
        for k in range(len(poly)):
            x0, y0 = poly[k]; x1, y1 = poly[(k + 1) % len(poly)]
            s += x0 * y1 - x1 * y0
        out[i] = abs(s) / 2
    return out

res = {}
for name in ('64', '256', 'R256'):
    xy = np.array(P[name]['xy']); N = len(xy)
    worst, worst_axis = 0.0, 0.0
    worst_theta = 0
    for th in np.arange(0, 180, 0.05 if N > 64 else 0.01):
        t = math.radians(th); nx, ny = math.cos(t), math.sin(t)
        s = np.sort(xy[:, 0] * nx + xy[:, 1] * ny)
        A = area_halfplane(nx, ny, s)
        i = np.arange(N)
        e = np.maximum(np.abs(i / N - A), np.abs((i + 1) / N - A)).max()
        if e > worst: worst, worst_theta = e, th
        if th in (0, 90): worst_axis = max(worst_axis, e)
    res[name] = dict(N=N, max_err_any_angle=worst, at_theta_deg=worst_theta, max_err_axis_aligned=worst_axis,
                     max_err_code_values=worst * 255, axis_code_values=worst_axis * 255)
    print(name, json.dumps(res[name]), flush=True)
json.dump(res, open(sys.argv[1], 'w') if len(sys.argv) > 1 else sys.stdout, indent=1)
