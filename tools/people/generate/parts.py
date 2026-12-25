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


def cut(points, faces, parts):
    """The part of each triangle, 0 for the base."""
    middle = (points @ TO_FIGURE.T)[faces].mean(1)
    of = np.zeros(len(faces), int)
    for i, part in enumerate(parts.values(), 1):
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
    glb.write(
        a.target, points[old], new.reshape(-1, 3), uv[old], source=g, normals=normals[old], name=a.target.stem,
        bones={"names": names, "parents": parents, "joints": joints, "weights": np.eye(len(names))[which]},
    )  # fmt: skip
    print(f"{a.target.name}: " + ", ".join(f"{n} {(of == i).sum()} triangles" for i, n in enumerate(names)))


if __name__ == "__main__":
    main()
