"""Stands a generated mesh up: level on its feet or its keel, facing us, its lowest point on the ground, in metres.

    python3 stand.py raw.glb out.glb --height 1.45 [--level auto|none|flat[:<nod>,<tilt>]|<nod>,<tilt>] [--turn auto|back|<degrees>] [--long 3.2]

Pixal3D keeps the picture's own camera: what was seen from above comes out tipped, what was seen three quarters comes out turned.
`--level auto` lays the plane that it would come to rest on flat; two numbers nod it forward and tilt it to its left by degrees instead.
`flat` puts the way it is thinnest upright, for a boat or a tray, and then nods and tilts it, as it faces us, by the degrees after the colon.
`--turn auto` finds the plane that it is most alike on both sides of, and turns that to face us (the nearer way; `back` is the other, if that was the tail).
`--height`, or `--long` for the longest side on the ground, in metres. It says the angles it took, so that they can be told again."""

from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
from scipy.spatial import ConvexHull, cKDTree

import glb


def about(axis, degrees):
    a = np.radians(degrees)
    c, s = np.cos(a), np.sin(a)
    m = np.eye(3)
    i, j = {"x": (1, 2), "y": (2, 0), "z": (0, 1)}[axis]
    m[i, i], m[i, j], m[j, i], m[j, j] = c, -s, s, c
    return m


def spread(points, faces, count, seed=0):
    """Points evenly over the surface."""
    a, b, c = (points[faces[:, i]] for i in range(3))
    area = np.linalg.norm(np.cross(b - a, c - a), axis=1)
    rng = np.random.default_rng(seed)
    f = rng.choice(len(faces), count, p=area / area.sum())
    u, v = rng.random((2, count, 1))
    over = u + v > 1
    u, v = np.where(over, 1 - u, u), np.where(over, 1 - v, v)
    return a[f] + (b[f] - a[f]) * u + (c[f] - a[f]) * v


def level(points, faces, most=40.0):
    """The turn that brings what it would rest on flat: of the planes that touch it from below and have its middle above them, the one with the
    widest foot, no more than `most` degrees from level."""
    hull = ConvexHull(points)
    middle = spread(points, faces, 20_000).mean(0)
    size = np.ptp(points[:, 1])
    corners = points[hull.vertices]
    best, turn = 0.0, np.eye(3)
    tried = []
    for n, d in zip(hull.equations[:, :3], hull.equations[:, 3]):
        if n[1] > -np.cos(np.radians(most)) or any(n @ t > 0.9995 for t in tried):
            continue
        tried.append(n)
        on = corners[corners @ n + d > -0.012 * size]
        if len(on) < 3:
            continue
        x = np.cross(n, (0, 0, 1.0))
        x /= np.linalg.norm(x)
        z = np.cross(n, x)
        flat = np.stack([on @ x, on @ z], 1)
        try:
            foot = ConvexHull(flat)
        except Exception:  # its points lie on a line
            continue
        inside = (foot.equations[:, :2] @ [middle @ x, middle @ z] + foot.equations[:, 2]).max()
        if inside < 0.02 * size and foot.volume > best:
            best = foot.volume
            axis = np.cross(n, (0, -1.0, 0))
            s, c = np.linalg.norm(axis), -n[1]
            if s < 1e-9:
                turn = np.eye(3)
                continue
            k = axis / s
            K = np.array([[0, -k[2], k[1]], [k[2], 0, -k[0]], [-k[1], k[0], 0]])
            turn = np.eye(3) + s * K + (1 - c) * K @ K
    return turn


def flat(points, faces):
    """The turn that brings the way it is thinnest upright, the nearer end up: for a boat, a tray, a fish, whatever does not stand on feet."""
    p = spread(points, faces, 20_000)
    up = np.linalg.svd(p - p.mean(0), full_matrices=False)[2][2]
    up = up * (1 if up[1] > 0 else -1)
    k, c = np.cross(up, (0, 1.0, 0)), up[1]
    K = np.array([[0, -k[2], k[1]], [k[2], 0, -k[0]], [-k[1], k[0], 0]])
    return np.eye(3) + K + K @ K / (1 + c)


def facing(points, faces):
    """By how many degrees about y it is to be turned so that its two sides mirror each other."""
    p = spread(points, faces, 4000)
    p = p - (p.min(0) + p.max(0)) / 2

    def odd(degrees):
        q = p @ about("y", degrees).T
        best = np.inf
        for shift in np.linspace(-0.08, 0.08, 9) * np.ptp(p, 0).max():  # the plane need not go through the middle of its box
            m = q * (-1, 1, 1) + (2 * shift, 0, 0)
            far = np.sort(cKDTree(q).query(m)[0])[: int(0.8 * len(m))]  # a head that is turned may differ
            best = min(best, far.mean())
        return best

    # Alike across is also what is long and round: of two planes at a right angle the one along the longer side wins by a little.
    tries = np.arange(-90, 90, 6)
    d = min(tries, key=odd)
    for step in (2, 0.5):
        d = min((d + step * k for k in range(-3, 4)), key=odd)
    return float(d)


def stood(points, faces, *, height=None, long=None, levelled="auto", turned="auto"):
    """The turn, the scale and the shift, and what was found."""
    after = np.eye(3)
    if levelled == "auto":
        turn = level(points, faces)
    elif levelled.startswith("flat"):
        nod, tilt = map(float, (levelled[5:] or "0,0").split(","))
        turn = flat(points, faces)
        after = about("z", -tilt) @ about("x", nod)
    elif levelled == "none":
        turn = np.eye(3)
    else:
        nod, tilt = map(float, levelled.split(","))
        turn = about("z", -tilt) @ about("x", nod)
    lean = np.degrees(np.arccos(np.clip(turn[1, 1], -1, 1)))
    p = points @ turn.T
    yaw = facing(p, faces) if turned == "auto" else facing(p, faces) + 180 if turned == "back" else float(turned)
    turn = after @ about("y", yaw) @ turn
    p = points @ turn.T
    size = np.ptp(p, 0)
    k = height / size[1] if height else long / max(size[0], size[2]) if long else 1.0
    p = p * k
    shift = -np.array([(p[:, 0].min() + p[:, 0].max()) / 2, p[:, 1].min(), (p[:, 2].min() + p[:, 2].max()) / 2])
    return turn, k, shift, lean, yaw


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", type=Path)
    parser.add_argument("target", type=Path)
    parser.add_argument("--height", type=float)
    parser.add_argument("--long", type=float)
    parser.add_argument("--level", default="auto")
    parser.add_argument("--turn", default="auto")
    a = parser.parse_args()
    g = glb.Glb(a.source)
    points, faces, normals, uv = g.mesh()
    turn, k, shift, lean, yaw = stood(points, faces, height=a.height, long=a.long, levelled=a.level, turned=a.turn)
    p = points @ turn.T * k + shift
    glb.write(a.target, p, faces, uv, source=g, normals=normals @ turn.T, name=a.target.stem)
    print(f"{a.target.name}: levelled by {lean:.1f} degrees, turned by {yaw:.1f}; {np.ptp(p[:, 0]):.2f} wide, {np.ptp(p[:, 1]):.2f} high, {np.ptp(p[:, 2]):.2f} deep, {len(faces)} triangles")


if __name__ == "__main__":
    main()
