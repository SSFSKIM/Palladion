"""Coarse outlines, of historical atlases say, brought out to our own coast: where two of them meet they stay as they are."""

from __future__ import annotations

import hashlib
import math
from pathlib import Path as File

import numpy as np

from .areas import area

#: How far a coarse outline may be from the coast that it stands for, in degrees of latitude: 45 km.
FAR = .4
#: What the coast is made of while it is found out whose it is, in radii of the Earth.
_COARSE = 4e-4

#: How far from an outline an island may lie that is no part of it and still goes to it: 17 km. Beyond that nobody has said whose it is.
NEAR = .15

#: Two outlines that leave a gap narrower than twice this, or overlap by as little, are neighbours, each drawn by itself.
GAP = .08

Region = list  # of open rings, each an array of points: what they hold by the nonzero rule


def fitted(rings: list[tuple[int, np.ndarray]]) -> list[tuple[int, Region]]:
    """Outer rings, clockwise, and holes, the other way, in degrees, each with whose it is, as far as our land goes. Land between an outline and the sea that nobody has goes to it where it is
    narrower than twice `FAR`, islands that lie before it with it; what lies out at sea is gone. The states of the world take half a minute, once: what is found is kept between runs."""
    from palladion.results import by_content

    from .atlas import FILE

    said = hashlib.sha256(File(__file__).read_bytes() + FILE.read_bytes())
    for k, r in rings:
        said.update(f"{k} {len(r)};".encode() + r.astype("<f8").tobytes())
    return by_content("coasts", said.hexdigest(), lambda: _fitted(rings))


def _fitted(rings: list[tuple[int, np.ndarray]]) -> list[tuple[int, Region]]:
    from . import atlas

    land = atlas.mainland()
    fine = np.split(np.degrees(land.at), land.starts[1:-1])
    coarse = [r[d > _COARSE] for r, d in zip(fine, np.split(land.detail, land.starts[1:-1]))]
    own: dict[int, Region] = {}
    for k, r in rings:
        own.setdefault(k, []).append(r)
    boxes = {k: _box(rings) for k, rings in own.items()}
    edges = [_box([r]) for r in fine]
    out = []
    for k, rings in own.items():
        west, south, east, north = boxes[k]
        middle, by = np.array([(west + east) / 2, 0]), np.array([max(math.cos(math.radians((south + north) / 2)), .1), 1])
        far = 2.5 * FAR
        box = np.array([west - far / by[0], max(south - far, -89.9), east + far / by[0], min(north + far, 89.9)])

        def here(region: Region) -> Region:
            """The part of it that is near, even both ways about the origin."""
            return [(c - middle) * by for r in region for t in (-360, 0, 360) if len(c := _clipped(r + (t, 0), box)) > 2]

        def of_land(rings: Region) -> Region:
            return here([r for r, b in zip(rings, edges) if len(r) > 2 and any(_touch(b + (t, 0, t, 0), box) for t in (-360, 0, 360))])

        mine = [(r - middle) * by for r in rings]
        others = here([r for o, b in boxes.items() if o != k and any(_touch(b + (t, 0, t, 0), box) for t in (-360, 0, 360)) for r in own[o]])
        frame = [(box[[[0, 1], [0, 3], [2, 3], [2, 1]]] - middle) * by]
        mine = _made("difference", mine, _thin(_made("intersection", mine, others))) or mine
        mine = _made("union", mine, _made("difference", _made("intersection", _closed(mine + others, GAP), _made("outset", mine, distance=2 * GAP)), others))
        filled = _made("union", mine, _made("difference", frame, of_land(coarse)))
        more = _made("difference", _made("intersection", _closed(filled, FAR), _made("outset", mine, distance=2 * FAR)), others)
        # The next ones find that taken.
        own[k] = [r / by + middle for r in _made("union", mine, more)]
        boxes[k] = _box(own[k])
        ends = _made("intersection", [(r - middle) * by for r in own[k]], of_land(fine))
        if ends := _before(ends, _made("outset", mine, distance=NEAR)):
            out.append((k, [r / by + middle for r in ends]))
    return out


def _closed(region: Region, by: float) -> Region:
    """It, with what is narrower than twice `by` between its parts."""
    return _made("outset", _made("outset", region, distance=by), distance=-by)


def _thin(region: Region) -> Region:
    """What of it is narrower than twice `GAP`."""
    inner = _made("outset", region, distance=-GAP)
    return _made("difference", region, _made("outset", inner, distance=1.5 * GAP)) if inner else region


def _before(rings: Region, near: Region) -> Region:
    """Those pieces of land, with their holes, that come into the region `near`."""
    if not rings:
        return rings
    outer = [r for r in rings if area(r) < 0]
    some = [r[::max(len(r) // 60, 1)] for r in outer]
    here = np.split(_holds(near, np.concatenate(some)), np.cumsum([len(r) for r in some])[:-1])
    middles = np.array([r.mean(0) for r in near])
    kept = [r for r, h in zip(outer, here) if h.any() or _holds([r], middles).any()]
    holes = [r for r in rings if area(r) > 0]
    return kept + [h for h in holes if any(_holds([r], h[:1])[0] for r in kept)]


def _holds(region: Region, points: np.ndarray) -> np.ndarray:
    """Which points lie in a region whose rings don't cross."""
    a = np.concatenate(region)
    b = np.concatenate([np.roll(r, -1, axis=0) for r in region])
    out = np.zeros(len(points), bool)
    for i in range(0, len(points), 512):
        x, y = points[i:i + 512].T[..., None]
        over = (a[:, 1] > y) != (b[:, 1] > y)
        at = a[:, 0] + (y - a[:, 1]) * (b[:, 0] - a[:, 0]) / np.where(a[:, 1] == b[:, 1], 1, b[:, 1] - a[:, 1])
        out[i:i + 512] = (over & (x < at)).sum(1) % 2 == 1
    return out


def _made(op: str, *regions: Region, **kw) -> Region:
    from palladion.client.vector import Path
    from palladion.ir import schema_fb as fb
    from palladion.mobject.typeset import measure_provider

    v = fb.PathVerb
    paths = [Path(np.concatenate([[v.MoveTo, *[v.LineTo] * (len(r) - 1), v.Close] for r in region]).astype(np.uint8) if region else np.zeros(0, np.uint8),
                  np.concatenate(region) if region else np.zeros((0, 2)), False) for region in regions]
    if op == "outset":
        kw |= dict(join="bevel")
    if not any(regions) or op == "intersection" and not all(regions):
        return []
    found = measure_provider().shape(op, paths, **kw).outline
    out, points, i = [], np.asarray(found.points, float), 0
    for verb in np.asarray(found.verbs):
        if verb == v.MoveTo:
            out.append([points[i:i + 1]])
        elif verb == v.LineTo:
            out[-1].append(points[i:i + 1])
        elif verb == v.CubicTo:
            a, (b, c, d), t = out[-1][-1][-1], points[i:i + 3], np.linspace(.25, 1, 4)[:, None]
            out[-1].append((1 - t) ** 3 * a + 3 * (1 - t) ** 2 * t * b + 3 * (1 - t) * t * t * c + t ** 3 * d)
        i += {v.Close: 0, v.CubicTo: 3}.get(verb, 1)
    # The engine's outer rings go the other way round.
    return [r for p in out if len(r := np.concatenate(p)[::-1]) > 2]


def _box(rings: Region) -> np.ndarray:
    p = np.concatenate(rings)
    return np.r_[p.min(0), p.max(0)]


def _touch(a, b) -> bool:
    return bool(a[0] <= b[2] and b[0] <= a[2] and a[1] <= b[3] and b[1] <= a[3])


def _clipped(ring: np.ndarray, box: np.ndarray) -> np.ndarray:
    """What a box has of a ring, with ways along the box's sides where the ring is out of it (Sutherland and Hodgman)."""
    for axis, side, sign in ((0, box[0], 1), (0, box[2], -1), (1, box[1], 1), (1, box[3], -1)):
        off = (ring[:, axis] - side) * sign
        if not len(ring) or (off >= 0).all():
            continue
        to, into = np.roll(ring, -1, axis=0), np.roll(off, -1)
        cross = (off >= 0) != (into >= 0)
        t = np.divide(off, off - into, out=np.zeros(len(off)), where=cross)
        met = ring + (to - ring) * t[:, None]
        met[:, axis] = side
        both = np.stack([ring, met], axis=1).reshape(-1, 2)
        ring = both[np.stack([off >= 0, cross], axis=1).ravel()]
    return ring
