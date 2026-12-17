"""Stroked draws of a pld-ir snapshot (JSON) in scene units, each sampled densely along its
verbs (MoveTo 0, LineTo 1, QuadTo 2, CubicTo 3, Close 4), and a Hausdorff distance."""
import struct

import numpy as np


def num(v):
    return struct.unpack(">f", bytes.fromhex(v.removeprefix("f32:")))[0] if isinstance(v, str) else float(v)


def affine(t):
    if t is None:
        return np.eye(3)
    if isinstance(t, dict):
        t = t.get("m", t)
    vals = [num(v) for v in (t if isinstance(t, list) else t.values())]
    a, b, c, d, e, f = vals[:6]
    return np.array([[a, c, e], [b, d, f], [0, 0, 1]])


def sample_path(verbs, pts, step=0.002):
    out, i, start, cur = [], 0, None, None

    def seg(ctrl):
        ctrl = np.array(ctrl)
        length = max(np.linalg.norm(np.diff(ctrl, axis=0), axis=1).sum(), 1e-9)
        n = max(2, int(length / step) + 1)
        t = np.linspace(0, 1, n)[:, None]
        k = len(ctrl) - 1
        from math import comb
        out.extend(sum(comb(k, j) * (1 - t) ** (k - j) * t ** j * ctrl[j] for j in range(k + 1)))

    for v in verbs:
        if v == 0:
            cur = start = pts[i]; i += 1
        elif v == 4:
            seg([cur, start]); cur = start
        else:
            n = {1: 1, 2: 2, 3: 3}[v]
            seg([cur, *pts[i:i + n]]); cur = pts[i + n - 1]; i += n
    if not verbs:
        out.extend(pts)
    return np.array(out) if out else np.zeros((0, 2))


def strokes(snap, raw=None):
    found = []

    def walk(v):
        if isinstance(v, dict):
            if v.get("_type") == "Draw2D" and v.get("stroke"):
                g = (v.get("geometry") or {}).get("value") or {}
                if raw is not None and not raw:
                    raw.append({k: v[k] for k in v if k != "geometry"})
                    raw.append({k: (g[k] if k != "points" else g[k][:3]) for k in g})
                pts = np.array([(num(q["x"]), num(q["y"])) for q in g.get("points", [])])
                if len(pts):
                    A = affine(v.get("scene_map") or v.get("transform"))
                    pts = pts @ A[:2, :2].T + A[:2, 2]
                    found.append(sample_path([int(x) for x in g.get("verbs", [])], pts))
                return
            for x in v.values():
                walk(x)
        elif isinstance(v, list):
            for x in v:
                walk(x)

    walk(snap)
    return found


def hausdorff(p, q, chunk=2000):
    def directed(a, b):
        worst = 0.0
        for k in range(0, len(a), chunk):
            d = np.sqrt(((a[k:k + chunk, None, :] - b[None, :, :]) ** 2).sum(-1)).min(1).max()
            worst = max(worst, d)
        return worst
    return max(directed(p, q), directed(q, p))
