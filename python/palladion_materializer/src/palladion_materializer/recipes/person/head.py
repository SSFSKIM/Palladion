"""A generated head whose face acts: the plain face laid on it takes the place of its skin from the forehead to the chin, painted with its colours;
hair, ears, a hat stay as they were made and go along with what moves beside them; eyes, teeth and a tongue lie inside."""

from __future__ import annotations

from dataclasses import dataclass, field

import numpy as np

from ..bake import covered
from ..clean import groups
from ..rays import dot, unit
from . import plain
from .fit import Room, similar  # noqa: F401
from .marks import Marks
from .plain import BROWS, LIPS_IN, LIPS_OUT, SIDES
from .surface import Near, Surface, filled, lab, looked_up, mean_of, normals, seen, sliced, smoothed, step

#: Of the face's width: how far within the edge of our skin the generated one ends, and how far that goes on under it.
EDGE, UNDER = .012, .010


def from_line(x: np.ndarray, line: np.ndarray) -> np.ndarray:
    """How far places are from a line of points."""
    a, v = line[:-1], np.diff(line, axis=0)
    t = np.clip(((x[:, None] - a) * v).sum(2) / np.maximum((v * v).sum(1), 1e-12), 0, 1)
    return np.linalg.norm(x[:, None] - (a + t[..., None] * v), axis=2).min(1)


@dataclass
class Head:
    marks: Marks
    room: Room
    face: Surface
    rest: Surface  # what stays of the generated head
    lids: list = field(default_factory=list)


class Skin:
    """What of a mesh is of the colour of its face: 1 skin, 0 hair, cloth, a lip."""

    def __init__(self, s: Surface, marks: Marks):
        from scipy.spatial import cKDTree

        self.lab = lab(s.colours)
        near = cKDTree(s.points).query(marks.at[[50, 280, 101, 330, 205, 425, 36, 266, 5, 195, 151, 9]], 12)[1]
        its = self.lab[near.ravel()]
        self.tone = np.median(its, 0)
        self.much = self.of(self.lab)

    def of(self, c: np.ndarray) -> np.ndarray:
        d = np.sqrt((((c - self.tone) / (24, 11, 11)) ** 2).sum(-1))
        return 1 - step(d, .9, 1.7)


def headed(plain_face: plain.Face, h: Surface, marks: Marks, log=lambda *_: None) -> Head:
    room, wide, f = Room(plain_face, marks, log), marks.wide, plain_face
    rest = f.points.copy()
    for e, its in zip(f.eyes, room.eyes):
        rest[e.on] = e.posed(its.high, its.low)
    at_rest = room(rest, f.points, f.deep)
    at_rest = _onto(f, room, at_rest, h, marks, log)
    shapes = _shapes(f, room, rest, at_rest)
    skin = Surface(at_rest, f.three, _layout(f), shapes=shapes)
    colour = _painted(f, room, skin, h, marks)
    skin.pictures["colour"] = colour
    left = _left(f, room, skin, h, marks, log)
    # Ours ends where it dips under theirs.
    by = f.edge * room.size
    skin, *_ = sliced(skin, by - (EDGE - UNDER) * wide)
    keep = f_side(skin, by, (EDGE - UNDER) * wide)
    skin = skin.only(keep)
    return Head(marks, room, skin, left)


def f_side(s: Surface, by: np.ndarray, least: float) -> np.ndarray:
    """The triangles of a sliced surface that lie on the far side of the cut."""
    level = np.concatenate([by - least, np.zeros(len(s.points) - len(by))])
    return level[s.faces].max(1) > 1e-12


def _open(f: plain.Face, room: Room, x: np.ndarray, more: float = 0.0) -> np.ndarray:
    """How far places are from the middle of either eye, 1 on the rim of its lids, as one sees it from in front."""
    out = np.full(len(x), np.inf)
    y = room.back(x)
    for e, its in zip(f.eyes, room.eyes):
        v = (y - its.middle) @ its.turn / its.size
        a, u, ahead = v @ e.a, v @ e.u, v @ e.f
        t = (a - e.ends[0]) / e.ends[1]
        high, low = (np.interp(.5, e.t, w) for w in (its.high, its.low))
        top, bottom = 1.03 * e.r * np.sin(high), 1.03 * e.r * np.sin(low)
        k = np.hypot((t - .5) / (.5 + more), (u - (top + bottom) / 2) / ((top - bottom) / 2 + more * e.r * 1.6))
        out = np.minimum(out, np.where(ahead > -.6 * e.r, k, np.inf))
    return out


def _onto(f, room, q, h, marks, log) -> np.ndarray:
    """Our skin brought onto the generated one, but for the lids and what lies inside."""
    wide = marks.wide
    rays_seen = seen(h.points, h.faces, ways=24) > .04
    outer = h.faces[rays_seen[h.faces].any(1)]
    near = Near(h.points, outer, unit(np.cross(h.points[outer[:, 1]] - h.points[outer[:, 0]], h.points[outer[:, 2]] - h.points[outer[:, 0]])))
    skin = Skin(h, marks)
    eyes = _open(f, room, q)
    lips = from_line(q, marks.at[LIPS_IN + LIPS_IN[:1]]) / wide
    may = step(eyes, 1.35, 2.3) * step(lips, .004, .02) * ~f.inner * (1 - step(f.lining, .1, .5))
    top = max(marks.at[list(BROWS[s][0]), 2].max() for s in SIDES) + .02 * wide
    first = q
    for again in range(3):
        n = normals(q, f.three)
        found = near(q, facing=n)
        there = near.at(h.points, found)
        off = dot(there - q, n)
        ok = (np.linalg.norm(there - q, axis=1) < (.07 if again == 0 else .05) * wide) & (near.at(skin.much, found) + (q[:, 2] < top) > .5) & (may > 0)
        ok &= f.mean @ ok.astype(float) > .6
        by = filled(np.where(ok, off, 0), (may > 0) & ~ok, f.mean)
        by = smoothed(by * may, f.mean, (12, 5, 2)[again])
        q = q + n * by[:, None]
    log(f"its skin lies {np.median(np.abs(off[ok & (may > .9)])) * 1000 * 0.2 / wide:.2f} mm from theirs (on a face 20 cm wide), moved by {np.percentile(np.linalg.norm(q - first, axis=1)[may > .9], 95) / wide:.1%} of its width at most")
    return q


def _shapes(f, room, rest, at_rest) -> dict[str, np.ndarray]:
    """What each shape does on this face, from where it stands at rest."""
    deep, here, out = f.deep, room(rest, f.points, f.deep), {}
    names = [str(n) for n in plain.data()["shapes"]]

    def gone(x: np.ndarray) -> np.ndarray:
        on = np.flatnonzero(np.abs(x - rest).max(1) > 1e-6)
        d = np.zeros_like(rest)
        d[on] = room(x[on], f.points[on], deep[on]) - here[on]
        return d

    for n in names:
        if not n.startswith("eye"):
            out[n] = gone(rest + f.shape(n))
    for e, its, side in zip(f.eyes, room.eyes, ("Left", "Right")):
        def lids(high, low, shut=0.0, e=e):
            x = rest.copy()
            x[e.on] = e.posed(high, low, shut)
            return x
        bell = np.sin(np.pi * np.clip(e.t, 0, 1)) ** .7
        tall = np.maximum(its.high - its.low, 0)
        one = gone(lids(its.high, its.low, 1.0))
        out["eyeBlink" + side], out[f"eyeBlink{side}.mid"] = one, gone(lids(its.high, its.low, .5)) - one / 2
        out["eyeWide" + side] = gone(lids(its.high + np.minimum(.30 * tall, .22) * bell, its.low - .05 * tall))
        out["eyeLookUp" + side] = gone(lids(its.high + np.minimum(.22 * tall, .16) * bell, its.low + .04 * tall))
        out["eyeLookDown" + side] = gone(lids(its.high - .42 * tall, its.low - .10 * tall * bell))
        squint = lids(its.high - .10 * tall, its.low + .26 * tall)
        out["eyeSquint" + side] = gone(squint + f.shape("eyeSquint" + side) * .6)
        for n in ("eyeLookIn", "eyeLookOut"):
            out[n + side] = gone(rest + f.shape(n + side))
        for n in (f"eyeSquint{side}", f"eyeLookIn{side}", f"eyeLookOut{side}", f"cheekSquint{side}", f"browDown{side}"):  # nothing goes through the ball
            out[n] = _clear(f, room, e, its, at_rest, out[n])
    return {n: d for n, d in out.items() if np.abs(d).max() > 1e-6}


def _clear(f, room, e, its, at_rest, d):
    c, r = room.there(its.middle), room.size * its.size * e.r
    on = e.on
    x = at_rest[on] + d[on]
    v = x - c
    far = np.linalg.norm(v, axis=1)
    least = np.minimum(np.linalg.norm(at_rest[on] - c, axis=1), e.least * r)
    d = d.copy()
    d[on] += np.where(far < least, least / np.maximum(far, 1e-9) - 1, 0)[:, None] * v
    return d


def _layout(f: plain.Face) -> np.ndarray:
    """Where each corner lies in the face's own picture: what is seen fills it, what lies inside gets a strip at its side."""
    uv = np.concatenate([f.uv[:, :3], f.uv[:, [0, 2, 3]]])
    quads = np.concatenate([f.quads[:, :3], f.quads[:, [0, 2, 3]]])
    ok = (quads[:, 0] != quads[:, 1]) & (quads[:, 1] != quads[:, 2]) & (quads[:, 2] != quads[:, 0])
    uv, deep = uv[ok], f.inner[f.three].all(1)
    low, high = (np.percentile(uv[~deep].reshape(-1, 2), p, axis=0) for p in (1, 99))
    low, high = low - (high - low) * .06, high + (high - low) * .06
    c = uv.mean(1)
    side = deep | ((c < low) | (c > high)).any(1)
    a = np.clip((uv - low) / (high - low), 0, 1) * (.93, .99) + (0, .005)
    l2, h2 = uv[side].reshape(-1, 2).min(0), uv[side].reshape(-1, 2).max(0)
    b = (uv - l2) / np.maximum(h2 - l2, 1e-6) * (.055, .98) + (.94, .01)
    return np.where(side[:, None, None], b, a)


def _painted(f, room, skin: Surface, h: Surface, marks: Marks, size: int = 2048) -> np.ndarray:
    from scipy.ndimage import distance_transform_edt

    q, wide = skin.points, marks.wide
    near = Near(h.points, h.faces)
    found = near(q)
    own = looked_up(h.pictures["colour"], (h.uv[found[0]] * found[1][..., None]).sum(1)) / 255
    eyes, lips = _open(f, room, q), from_line(q, marks.at[LIPS_IN + LIPS_IN[:1]]) / wide
    tone = Skin(h, marks)
    like = tone.of(lab(own))
    # Round the open eye: what a generator paints or models there, lashes, their shade, the white, is no colour of a lid.
    bad = np.clip(1 - step(eyes, 1.25, 1.5) + (1 - step(eyes, 1.5, 2.3)) * step(1 - like, .35, .75), 0, 1)
    lining = step(f.lining, .05, .4)
    inside = np.clip(f.inner * (1 - lining) + (1 - step(lips, .004, .009)), 0, 1)
    bad = np.clip(smoothed(np.maximum(bad, lining), f.mean, 2), 0, 1)
    whole = filled(own, (bad > .02) | (inside > .5), f.mean)
    mouth = np.array([.33, .10, .09])
    behind = step(f.deep, 0, .6)[:, None]
    lip = whole * (1 - behind) + mouth * behind
    uv = (skin.uv * size).reshape(-1, 3 * 2).reshape(-1, 2)
    out, much = np.zeros((size * size, 3), "f4"), np.zeros(size * size, bool)
    for part in covered(uv, np.arange(len(uv)).reshape(-1, 3), size, size):
        x, y, t, b, c = part()
        ok = (x >= 0) & (x < size) & (y >= 0) & (y < size)
        x, y, t, b, c = x[ok], y[ok], t[ok], b[ok], c[ok]
        share = np.stack([1 - b - c, b, c], 1)
        mix = lambda v: (v[f.three[t]] * (share if v.ndim == 1 else share[..., None])).sum(1)  # noqa: B023, E731
        g = near(mix(q), among=6)
        colour = looked_up(h.pictures["colour"], (h.uv[g[0]] * g[1][..., None]).sum(1)) / 255
        k, i = mix(bad)[:, None], step(mix(inside), .2, .8)[:, None]
        colour = colour * (1 - k) + mix(whole) * k
        colour = colour * (1 - i) + mix(lip) * i
        out[y * size + x], much[y * size + x] = colour, True
    j, i = distance_transform_edt(~much.reshape(size, size), return_distances=False, return_indices=True)
    return (np.clip(out.reshape(size, size, 3)[j, i], 0, 1) * 255 + .5).astype(np.uint8)


def _left(f, room, skin: Surface, h: Surface, marks: Marks, log) -> Surface:
    """The generated head without what our skin takes the place of."""
    wide, q = marks.wide, skin.points
    front = f.three[~f.inner[f.three].any(1) & (f.lining[f.three].max(1) < .5)]
    near = Near(q, front)
    some = np.flatnonzero(np.linalg.norm(h.points - marks.at[1], axis=1) < 1.5 * wide)
    p = h.points[some]
    found = near(p)
    at, n = near.at(q, found), unit(near.at(normals(q, f.three), found))
    over, far = dot(p - at, n) / wide, np.linalg.norm(p - at, axis=1) / wide
    edge = near.at(f.edge, found) * room.size
    eyes = _open(f, room, p)
    tone = Skin(h, marks)
    top = max(marks.at[list(BROWS[s][0]), 2].max() for s in SIDES) + .02 * wide
    hair = (tone.much[some] < .5) & (p[:, 2] > top) & (over > -.004)
    level = np.where((far < .10) & ((over < .012) | (eyes < 1.7)) & ~hair, edge - EDGE * wide, -.01 * wide)
    level = np.where((eyes < 1.5) & (over < .10) & (over > -.2), np.maximum(level, .01 * wide), level)
    whole = np.full(len(h.points), -.02 * wide)
    whole[some] = level
    mean = mean_of(h.faces, len(h.points))
    whole = smoothed(whole, mean, 2)
    s, level = sliced(h, whole)[:2]
    s = s.only(level[s.faces].min(1) < -1e-12)
    of = groups(len(s.points), s.faces[:, [0, 1]].ravel(), s.faces[:, [1, 2]].ravel())
    many = np.bincount(of[s.faces[:, 0]], minlength=of.max() + 1)
    s = s.only(many[of[s.faces[:, 0]]] > 150)
    log(f"{len(h.faces) - len(s.faces)} of its {len(h.faces)} triangles make place for our skin")
    return s
