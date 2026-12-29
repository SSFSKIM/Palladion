"""What a head wears before its face. Glasses are taken off before a face that acts is laid on, and put on again as a thing of their own: a mesh
that was made has them grown together with brows and cheeks, so their rims are drawn anew, as thick and as round as they are there."""

from __future__ import annotations

from dataclasses import dataclass, replace

import numpy as np

from ..clean import groups
from ..colour import lab, rgb, step
from ..rays import Rays, unit
from . import plain
from .marks import Marks
from .plain import BROWS, IRIS, SIDES
from .surface import Surface, tubes, without


@dataclass
class Glasses:
    which: np.ndarray  # the triangles of the head that are glasses, or stick to them
    as_made: Surface  # those
    frame: Surface


def glasses(s: Surface, marks: Marks, skin: np.ndarray, log=lambda *_: None) -> Glasses | None:
    """``skin``: how much each point is of the colour of the face."""
    wide, at, p = marks.wide, marks.at, s.points
    nose, top = at[1], max(at[list(BROWS[side][0]), 2].max() for side in SIDES)
    ears = max(at[234, 1], at[454, 1])
    there = (np.abs(p[:, 0] - nose[0]) < .75 * wide) & (p[:, 2] > nose[2] - .05 * wide) & (p[:, 2] < top + .12 * wide) & (p[:, 1] < ears + .25 * wide)
    thin, of = tubes(s, wide, there & (skin < .6), .035, False)
    if not thin.any():
        return None
    x, piece = p[s.faces].mean(1), of[s.faces[thin, 0]]
    names, first = np.unique(piece, return_inverse=True)
    span = np.array([np.ptp(x[thin][first == i], axis=0) for i in range(len(names))])
    # A rim goes round an eye: there is some of it above it, below it and at both sides, seen from in front.
    round_ = np.zeros(len(names), int)
    for side in SIDES:
        eye = at[IRIS[side][0]]
        v = (x[thin] - eye)[:, [0, 2]] / wide
        far, quarter = np.hypot(*v.T), ((np.arctan2(v[:, 1], v[:, 0]) + np.pi / 4) // (np.pi / 2)).astype(int) % 4
        ok = (far > .09) & (far < .32) & (x[thin, 1] < eye[1] + .12 * wide)  # nearer are lashes that were modelled
        has = np.zeros((len(names), 4), bool)
        has[first[ok], quarter[ok]] = True
        round_ = np.maximum(round_, has.sum(1))
    front = (span[:, 0] > .15 * wide) & (round_ >= 3)
    if not front.any():
        return None
    from scipy.spatial import cKDTree

    its = front.copy()
    for _ in range(3):  # its arms, which a mesh often has as pieces of their own
        near = cKDTree(x[thin][its[first]]).query(x[thin], distance_upper_bound=.05 * wide)[0] < np.inf
        its |= (np.bincount(first, near, len(names)) > 0) & (span[:, 0] + span[:, 1] > .05 * wide)
    which = np.zeros(len(s.faces), bool)
    which[np.flatnonzero(thin)[its[first]]] = True
    rims = [_rim(x, which, at[IRIS[side][0]], wide) for side in SIDES]
    if None in rims:
        return None
    c = lab(s.colours)[s.faces].mean(1)
    like = np.linalg.norm((c - np.median(c[which], 0)) * (.7, 1, 1), axis=1) < 14
    parts, out, inside = [], which.copy(), np.zeros(len(which), bool)
    for r in rims:  # what is of its colour where a rim goes on, lying on the skin
        far, off = r.of(x)
        inside |= (far < -max(4 * r.thick, .04 * wide)) & (off < .2 * wide)
        out |= like & (np.abs(far) < 1.6 * r.thick) & (np.abs(off) < .05 * wide)
        t = np.linspace(-np.pi, np.pi, 97)[:-1]
        parts.append(_tube(r.at(t), r.thick, r.deep, True))
    a, b = (r.at(np.array([way]))[0] for r, way in zip(rims, (np.pi, 0.0)))
    between = like & (x[:, 0] > b[0]) & (x[:, 0] < a[0]) & (np.abs(x[:, 2] - (a[2] + b[2]) / 2 - .03 * wide) < .10 * wide) & (x[:, 1] < max(a[1], b[1]) + .03 * wide)
    # Over the nose goes a bridge. Without one these are lashes, each eye with its own.
    if a[0] - b[0] > .1 * wide:  # rims that all but touch need none
        along = np.unique((6 * ((x[between | which & (x[:, 0] > b[0]) & (x[:, 0] < a[0]), 0] - b[0]) / (a[0] - b[0]))).astype(int))
        if not {2, 3} <= set(along.tolist()):
            return None
    out |= between
    thick = min(r.thick for r in rims)
    parts.append(_bridge(x[between], rims, thick, wide))
    outer = np.array([rims[1].at(np.array([np.pi]))[0][0], rims[0].at(np.array([0.0]))[0][0]])
    arms = which & ((x[:, 0] < outer[0] - .3 * thick) | (x[:, 0] > outer[1] + .3 * thick))
    arms = s.only(arms)
    parts.append(replace(arms, uv=np.full_like(arms.uv, .5)))
    for r, way in zip(rims, (0.0, np.pi)):  # left first: each from its rim to where it ends
        hinge = r.at(np.array([way]))[0]
        parts += _mended(arms.points[(arms.points[:, 0] > hinge[0]) == (way == 0)], hinge, ears, thick, wide)
    out &= ~inside
    shift = np.cumsum([0, *(len(q.points) for q in parts)])
    frame = Surface(np.concatenate([q.points for q in parts]), np.concatenate([q.faces + k for q, k in zip(parts, shift)]), np.concatenate([q.uv for q in parts]))
    as_made = s.only(out)
    frame.pictures["colour"] = np.full((4, 4, 3), np.round(rgb(np.median(c[which], 0)) * 255), "u1")
    log(f"it wears glasses, their rims {np.mean([r.thick for r in rims]) / wide * 320:.1f} mm thick (on a face 16 cm wide)")
    return Glasses(out, as_made, frame)


@dataclass
class _Rim:
    eye: np.ndarray
    middle: np.ndarray
    go: np.ndarray  # how far the rim is from there each way round, as waves
    plane: np.ndarray
    thick: float  # half of it, as one sees it from in front
    deep: float

    def far(self, a: np.ndarray) -> np.ndarray:
        return _waves(a) @ self.go

    def at(self, a: np.ndarray) -> np.ndarray:
        v = self.middle + self.far(a)[:, None] * np.stack([np.cos(a), np.sin(a)], 1)
        return np.stack([self.eye[0] + v[:, 0], np.c_[v, np.ones(len(v))] @ self.plane, self.eye[2] + v[:, 1]], 1)

    def of(self, x: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """How far places are outside of it, seen from in front, and how far behind."""
        v = (x - self.eye)[:, [0, 2]]
        w = v - self.middle
        return np.hypot(*w.T) - self.far(np.arctan2(w[:, 1], w[:, 0])), x[:, 1] - np.c_[v, np.ones(len(v))] @ self.plane


def _waves(a: np.ndarray) -> np.ndarray:
    return np.stack([np.ones_like(a), *(g(k * a) for k in (1, 2, 3, 4) for g in (np.cos, np.sin))], -1)


def _rim(x: np.ndarray, which: np.ndarray, eye: np.ndarray, wide: float) -> _Rim | None:
    v = (x - eye)[:, [0, 2]]
    its = which & (np.hypot(*v.T) < .32 * wide) & (np.hypot(*v.T) > .09 * wide) & (x[:, 1] < eye[1] + .12 * wide)
    if its.sum() < 60:
        return None
    v, y = v[its], x[its, 1]
    middle, w = (v.max(0) + v.min(0)) / 2, np.ones(len(v))
    far, m = np.hypot(*(v - middle).T), _waves(np.arctan2(*(v - middle).T[::-1]))
    soft = np.diag([0, *np.repeat([.01, .04, .6, 1.5], 2)]) * len(v)  # a part of it that isn't known is as round as the rest
    for _ in range(8):
        go = np.linalg.solve(m.T @ (m * w[:, None]) + soft, m.T @ (far * w))
        off = np.abs(far - m @ go)
        w = 1 / (1 + (off / (.010 * wide)) ** 2)
    ok = off < .03 * wide
    plane = np.linalg.lstsq(np.c_[v[ok], np.ones(ok.sum())], y[ok], rcond=None)[0]
    back = np.abs(y[ok] - np.c_[v[ok], np.ones(ok.sum())] @ plane)
    size = lambda q: float(np.clip(np.percentile(q, 80), .006 * wide, .025 * wide))  # noqa: E731
    return _Rim(eye, middle, go, plane, size(off[ok]), size(back))


def _tube(line: np.ndarray, thick: float, deep: float, closed: bool, around: int = 8) -> Surface:
    """A tube along a line that lies about in a plane before us, so thick there and so deep."""
    n = len(line)
    go = np.roll(line, -1, 0) - np.roll(line, 1, 0) if closed else np.gradient(line, axis=0)
    go = unit(go)
    from_ = np.array([0, -1.0, 0]) if np.abs(go[:, 1]).max() < .9 else np.array([0, 0, 1.0])  # an arm goes straight back
    ahead = unit(from_ - (go @ from_)[:, None] * go)
    aside = np.cross(go, ahead)
    t = (np.arange(around) + .5) / around * 2 * np.pi
    p = line[:, None] + thick * np.cos(t)[None, :, None] * aside[:, None] + deep * np.sin(t)[None, :, None] * ahead[:, None]
    i, j = np.meshgrid(np.arange(n if closed else n - 1), np.arange(around), indexing="ij")
    k, up = (j + 1) % around, (i + 1) % n
    f = plain.three(np.stack([i * around + j, i * around + k, up * around + k, up * around + j], -1).reshape(-1, 4))
    q = p.reshape(-1, 3)
    out = np.einsum("ij,ij->i", np.cross(q[f[:, 1]] - q[f[:, 0]], q[f[:, 2]] - q[f[:, 0]]), q[f].mean(1) - line[(f[:, 0] // around)])
    f = f[:, ::-1] if out.sum() < 0 else f
    return Surface(q, f, np.full((len(f), 3, 2), .5))


def _bridge(x: np.ndarray, rims: list[_Rim], thick: float, wide: float) -> Surface:
    """From rim to rim over the nose, where there is most of it."""
    a, b = (r.at(np.array([way]))[0] for r, way in zip(rims, (.82 * np.pi, .18 * np.pi)))
    t = np.linspace(0, 1, 15)
    line = a + (b - a) * t[:, None] + np.outer(np.sin(np.pi * t), (0, -.01 * wide, .012 * wide))
    if len(x) > 40:
        s = (x[:, 0] - a[0]) / (b[0] - a[0])
        near = np.exp(-.5 * ((t[2:-2, None] - s) / .06) ** 2)
        enough = near.sum(1) > 4
        if enough.sum() > 6:
            got = np.stack([(near * x[:, i]).sum(1) / np.maximum(near.sum(1), 1e-9) for i in (1, 2)], 1)
            way = np.polynomial.polynomial.polyfit(np.r_[0, t[2:-2][enough], 1], np.r_[a[None, 1:], got[enough], b[None, 1:]], 3, w=np.r_[3, np.ones(enough.sum()), 3])
            line[:, 1:] = np.polynomial.polynomial.polyval(t, way).T
            line[:, 1] -= .4 * thick
    return _tube(line, thick, thick, False)


def _mended(arm: np.ndarray, hinge: np.ndarray, ear: float, thick: float, wide: float) -> list[Surface]:
    """What an arm of them lacks from its rim to the ear, as tubes: of a mesh's it is often only some that stands free. ``arm``: its points."""
    if len(arm) < 60:
        return []
    line, by = [hinge], .02 * wide
    ends = float(np.percentile(arm[:, 1], 98))
    at = np.floor((arm[:, 1] - hinge[1]) / by).astype(int)
    for k in range(1, int((ends - hinge[1]) / by)):
        if (at == k).sum() > 5:
            line.append(np.median(arm[at == k], 0))
    if len(line) < 6:
        return []
    last = np.array(line[len(line) // 2:])
    go = np.polyfit(last[:, 1], last, 1)[0]
    line, out = np.array([*line, last[-1] + go * float(np.clip(ear - last[-1, 1], 0, .35 * wide))]), []
    for a, b in zip(line, line[1:]):
        if b[1] - a[1] > 1.6 * by or a[1] == hinge[1]:
            out.append(_tube(a + (b - a) * np.linspace(-.05, 1.05, 12)[:, None], .9 * thick, .9 * thick, False))
    return out


def off(s: Surface, which: np.ndarray, marks: Marks) -> Surface:
    """The head without them."""
    f = s.faces[which]
    return without(s, which, groups(len(s.points), f[:, [0, 1]].ravel(), f[:, [1, 2]].ravel()), marks.wide)


def before(frame: Surface, face: Surface, marks: Marks) -> Surface:
    """The frame so far forward that the skin which was laid on the face lies behind it everywhere, its arms less and less towards the ears."""
    p, wide = frame.points, marks.wide
    front, ears = p[:, 1].min(), max(marks.at[234, 1], marks.at[454, 1])
    rims = p[:, 1] < marks.at[IRIS["left"][0], 1] + .05 * wide
    hit = Rays(face.points, face.faces).cast(p[rims] * (1, 0, 1) + (0, front - wide, 0), np.broadcast_to((0.0, 1.0, 0.0), (rims.sum(), 3)))
    deep = np.where(hit.face >= 0, p[rims, 1] - (front - wide + hit.far), -np.inf)
    by = float(np.clip(np.percentile(deep, 99) + .002 * wide, 0, .06 * wide))
    return replace(frame, points=p - np.outer(by * (1 - step((p[:, 1] - front) / (ears - front), .3, 1)), (0, 1, 0)))


def under(x: np.ndarray, frame: Surface, wide: float, near: float = .012) -> np.ndarray:
    """How much places lie behind the frame, seen from in front: what a picture or a mesh has for their colour is the frame's or its shade."""
    from scipy.spatial import cKDTree

    p = np.concatenate([frame.points, frame.points[frame.faces].mean(1)])
    far, i = cKDTree(p[:, [0, 2]]).query(x[:, [0, 2]])
    return (1 - step(far / wide, near, near + .010)) * (np.abs(p[i, 1] - x[:, 1]) < .3 * wide)


def coloured(frame: Surface, seen: Surface, skin: np.ndarray) -> Surface:
    """The frame in one colour: a rim is so thin that a picture of it lies half beside it. ``seen``: it in what the picture shows there; ``skin``: the colour behind."""
    c = lab(seen.colours)
    far = np.linalg.norm((c - skin) * (.7, 1, 1), axis=1)
    colour = np.median(c[far >= np.percentile(far, 65)], 0)
    return replace(frame, pictures={"colour": np.full((4, 4, 3), np.round(rgb(colour) * 255), "u1")})
