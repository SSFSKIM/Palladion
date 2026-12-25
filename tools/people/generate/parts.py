"""Joints for a thing: an author's cut into parts, each with one bone that it moves with whole.

    python3 parts.py thing.glb out.glb thing.parts.toml

The mesh stands as `stand.py` leaves it. Places are in the figure's own metres as `bones.py --plan` draws them with rulers: x to its left,
y behind it, z up. What no part holds stays with the first bone, `base`.

    [tube]
    joint = [0, 0, 1.38]                                     # what it turns about
    holds = [{ rod = [[-.7, 0, 1.5], [.7, 0, 1.25], .12] }]  # what lies within .12 of the line between two places
    leaves = [{ box = [[-.1, .1], [-.1, .1], [1.2, 1.36]] }] # what is not of it after all
    [knob]
    under = "tube"                                           # goes with the tube
    joint = [.1, 0, 1.3]
    holds = [{ ball = [[.1, 0, 1.3], .05] }]

    ["left oar"]                                             # another file, laid from one place to another, its narrow end first
    joint = [.72, 0, .9]
    file = "oar.glb"
    from = [.08, 0, 1.0]
    to = [2.4, 0, .64]
    wide = .15                                               # its broad end, in metres
    broad = [0, 0, 1]                                        # which way that is broad
    drops = [{ ball = [[.46, .1, .3], .06] }]                # what of it is cut away, as its own plan has it; the cut is closed

A part is cut out along whole triangles, so that it moves without pulling at the rest; where it was grown on it leaves a hole."""

from __future__ import annotations

import argparse
import tomllib
from pathlib import Path

import numpy as np

import glb

TO_FIGURE = np.array([[1.0, 0, 0], [0, 0, -1], [0, 1, 0]])  # glTF's y up, facing z -> z up, facing -y


def within(p, shapes):
    out = np.zeros(len(p), bool)
    for shape in shapes:
        ((kind, of),) = shape.items()
        if kind == "box":
            lo, hi = np.array(of, float).T
            out |= ((p >= lo) & (p <= hi)).all(1)
        elif kind == "ball":
            out |= np.linalg.norm(p - np.array(of[0], float), axis=1) <= of[1]
        elif kind == "rod":
            a, b = np.array(of[0], float), np.array(of[1], float)
            t = np.clip((p - a) @ (b - a) / ((b - a) @ (b - a)), 0, 1)[:, None]
            out |= np.linalg.norm(p - a - t * (b - a), axis=1) <= of[2]
        elif kind == "above":
            out |= (p - np.array(of[0], float)) @ np.array(of[1], float) >= 0
        else:
            raise KeyError(f"{kind!r}: a part holds what is in a box, a ball, a rod or above a plane")
    return out


def closed(points, faces, normals, uv, gone):
    """The same without some triangles, each hole that this leaves closed by a lid."""
    one = np.unique(np.round(points * 1e5).astype(np.int64), axis=0, return_inverse=True)[1].ravel()
    kept = faces[~gone]
    edges = np.concatenate([kept[:, [0, 1]], kept[:, [1, 2]], kept[:, [2, 0]]])
    twice = {tuple(e) for e in one[edges].tolist()}
    follows = {one[a]: (one[b], a) for a, b in edges if (one[b], one[a]) not in twice}
    points, normals, uv, lids = list(points), list(normals), list(uv), []
    while follows:
        k = next(iter(follows))
        ring = []
        while k in follows:
            k, corner = follows.pop(k)
            ring.append(corner)
        if len(ring) < 3:
            continue
        p = np.array([points[c] for c in ring])
        n = -np.cross(p - p.mean(0), np.roll(p, -1, 0) - p.mean(0)).sum(0)
        first = len(points)
        points += [*p, p.mean(0)]
        normals += [n / max(np.linalg.norm(n), 1e-12)] * (len(ring) + 1)
        uv += [uv[ring[0]]] * (len(ring) + 1)
        lids += [(first + (i + 1) % len(ring), first + i, first + len(ring)) for i in range(len(ring))]
    return np.array(points), np.concatenate([kept, np.array(lids, int).reshape(-1, 3)]), np.array(normals), np.array(uv)


def laid(path, start, stop, wide, broad, drops=()):
    """A long thing's points in the figure's own ways, its narrow end at `start` and its broad one at `stop`."""
    g = glb.Glb(path)
    points, faces, normals, uv = g.mesh()
    if drops:
        points, faces, normals, uv = closed(points, faces, normals, uv, within((points @ TO_FIGURE.T)[faces].mean(1), drops))
        used, new = np.unique(faces, return_inverse=True)
        points, normals, uv, faces = points[used], normals[used], uv[used], new.reshape(-1, 3)
    p = points - points.mean(0)
    ways = np.linalg.svd(p[:: max(1, len(p) // 20_000)], full_matrices=False)[2]
    q = p @ ways.T
    q[:, 0] -= (q[:, 0].min() + q[:, 0].max()) / 2
    third = np.ptp(q[:, 0]) / 3
    if np.ptp(q[q[:, 0] < -third / 2, 1]) > np.ptp(q[q[:, 0] > third / 2, 1]):
        ways[0] *= -1
        q[:, 0] *= -1
    if np.linalg.det(ways) < 0:
        ways[2] *= -1
        q[:, 2] *= -1
    start, stop = np.array(start, float), np.array(stop, float)
    along = (stop - start) / np.linalg.norm(stop - start)
    across = np.array(broad, float) - (np.array(broad, float) @ along) * along
    across /= np.linalg.norm(across)
    to = np.stack([along, across, np.cross(along, across)])
    size = np.array([np.linalg.norm(stop - start) / np.ptp(q[:, 0])] + [wide / np.ptp(q[q[:, 0] > third, 1])] * 2)
    q[:, 1:] -= np.median(q[abs(q[:, 0]) < third / 2, 1:], 0)  # its shaft runs along the line
    n = (normals if normals is not None else glb.normals_of(points, faces)) @ ways.T / size
    n = n @ to
    return g, (q * size) @ to + (start + stop) / 2, faces, n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9), uv


def cut(points, faces, parts):
    """The part of each triangle, 0 for the base."""
    middle = (points @ TO_FIGURE.T)[faces].mean(1)
    of = np.zeros(len(faces), int)
    for i, part in enumerate(parts.values(), 1):
        if "holds" not in part:
            continue
        of[within(middle, part["holds"]) & ~within(middle, part.get("leaves", ()))] = i
    # A few stray triangles among another part's go with their neighbours.
    for _ in range(3):
        count = np.zeros((len(points), len(parts) + 1))
        for c in range(3):
            np.add.at(count, (faces[:, c], of), 1)
        round_it = count[faces].sum(1)
        round_it[np.arange(len(of)), of] += 1.5
        of = round_it.argmax(1)
    return of


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", type=Path)
    parser.add_argument("target", type=Path)
    parser.add_argument("parts", type=Path)
    a = parser.parse_args()
    g = glb.Glb(a.source)
    points, faces, normals, uv = g.mesh()
    parts = tomllib.loads(a.parts.read_text())
    whole, one = np.unique(np.round(points * 1e5).astype(np.int64), axis=0, return_inverse=True)
    first = np.unique(one.ravel(), return_index=True)[1]
    of = cut(points[first], one.ravel()[faces], parts)
    # Points that two parts share become one for each.
    pairs, new = np.unique(np.stack([faces.ravel(), np.repeat(of, 3)], 1), axis=0, return_inverse=True)
    old, which = pairs.T
    names = ["base", *parts]
    joints = np.array([[0, 0, 0], *(p["joint"] for p in parts.values())], float) @ TO_FIGURE
    parents = [-1, *(names.index(p.get("under", "base")) for p in parts.values())]
    more = []
    for name, part in parts.items():
        if "file" in part:
            g2, p, f, n, uv2 = laid(a.parts.parent / part["file"], part["from"], part["to"], part["wide"], part.get("broad", (0, 0, 1)), part.get("drops", ()))
            more.append({"name": name, "bone": name, "source": g2, "points": p @ TO_FIGURE, "faces": f, "normals": n @ TO_FIGURE, "uv": uv2})
    glb.write(
        a.target, points[old], new.reshape(-1, 3), uv[old], source=g, normals=normals[old], name=a.target.stem, more=more,
        bones={"names": names, "parents": parents, "joints": joints, "weights": np.eye(len(names))[which]},
    )  # fmt: skip
    of = np.concatenate([of, *(np.full(len(m["faces"]), names.index(m["bone"])) for m in more)])
    print(f"{a.target.name}: " + ", ".join(f"{n} {(of == i).sum()} triangles" for i, n in enumerate(names)))


if __name__ == "__main__":
    main()
