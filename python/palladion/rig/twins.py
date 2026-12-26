"""The parts of a head that are drawn by themselves, an ear, its ring, a lock, a strand, the line of a nose, where two views of it change places.

What both views have goes from the one to the other by itself, whatever the skin or the hair about it does (`pairs`): its outline is halfway between the two, a corner
between corners. What only one of them has does not stay there half: it goes into the outline that both share, or a lock back to its root (`onto`)."""

from __future__ import annotations

from typing import NamedTuple, Sequence

import numpy as np

from palladion.ir import schema_fb as fb

from .bend import cubics
from .meets import Lies, Met, drawn_back, looks
from .parts import all_along
from .sheet import _picture as picture_of

#: How far an outline turns at a corner, in radians, and in how many steps each of its curves is walked.
CORNER, STEPS = .6, 12


def pairs(mine: Sequence, theirs: Sequence, near: float) -> dict[int, tuple]:
    """The parts that two views both draw by themselves: about as large, in about one colour, and the nearest to each other where the views change, no farther
    than `near`. `mine`, `theirs`: the paths of the two that go together, each its `Lies`, the path and its shape. For the nth of mine the two as they lie."""
    a, b = ({k: Part.of(*them[k]) for k in small(them)} for them in (mine, theirs))
    far = {(i, j): float(np.linalg.norm(p.middle - q.middle)) for i, p in a.items() for j, q in b.items()
           if p.looks[3] == q.looks[3] and p.closed == q.closed and np.abs(np.subtract(p.looks, q.looks)).max() < .3 and .3 < q.size / max(p.size, 1e-9) < 3.4}
    out, taken = {}, set()
    for (i, j), d in sorted(far.items(), key=lambda v: v[1]):
        if d < near and i not in out and j not in taken:
            out[i] = a[i], b[j]
            taken.add(j)
    return out


class Part(NamedTuple):
    """A path where it lies. `line`: places along it, `far`: how far along each is, `corners`: which of them are corners, or the ends of an open one."""

    points: np.ndarray
    line: np.ndarray
    far: np.ndarray
    corners: np.ndarray
    closed: bool
    looks: tuple

    @staticmethod
    def of(lies: Lies, h, shape) -> "Part":
        p = lies.there(shape.points)
        (curves, _), *more = cubics(shape.verbs, p)
        closed = len(more) == 0 and np.linalg.norm(curves[0, 0] - curves[-1, 3]) < 1e-3 * float(np.ptp(p, axis=0).max())
        t = np.linspace(0, 1, STEPS, endpoint=False)[:, None]
        a, b, c, d = (curves[:, k, None] for k in range(4))
        line = np.r_[((1 - t) ** 3 * a + 3 * t * (1 - t) ** 2 * b + 3 * t * t * (1 - t) * c + t ** 3 * d).reshape(-1, 2), curves[-1:, 3]]
        on = np.arange(0, len(line), STEPS)
        way = np.diff(line, axis=0)
        first, last = way[on[:-1]], way[on[1:] - 1]
        before = np.roll(last, 1, axis=0)
        turn = np.abs(np.arctan2(before[:, 0] * first[:, 1] - before[:, 1] * first[:, 0], (before * first).sum(1)))
        corners = on[:-1][turn > CORNER] if closed else np.array([0, len(line) - 1])
        return Part(p, line, np.r_[0, np.cumsum(np.linalg.norm(way, axis=1))], corners, bool(closed), looks(h))

    @property
    def middle(self) -> np.ndarray:
        return (self.line.min(0) + self.line.max(0)) / 2

    @property
    def size(self) -> float:
        return float(np.ptp(self.line, axis=0).max())

    def _walk(self, start: int, back: bool) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """Its places from one of them on, all round if it is closed: how far each is along, where it is, and how far along the corners are."""
        long, far, line = self.far[-1], self.far, self.line
        if self.closed:
            k = np.r_[np.arange(start, len(line) - 1), np.arange(0, start + 1)]
            far, line = np.where(k < start, far[k] + long, far[k]) - far[start], line[k]
            far[-1] = long
        turned = np.sort((self.far[self.corners] - self.far[start]) % long) if self.closed else np.array([0.0])
        return (long - far[::-1], line[::-1], np.sort((long - turned) % long)) if back else (far, line, turned)

    def onto(self, other: "Part") -> np.ndarray:
        """Where its points are when it has the other's outline: as far along between the same corners, the way round and from where on the two are nearest."""
        area = lambda q: float(q[:, 0] @ np.roll(q[:, 1], -1) - q[:, 1] @ np.roll(q[:, 0], -1))  # noqa: E731
        if self.closed:
            backs = (area(self.line) * area(other.line) < 0,)
            by_corners = len(self.corners) == len(other.corners) and len(self.corners) > 0
            starts = other.corners if by_corners else range(0, len(other.line) - 1, max(1, (len(other.line) - 1) // 48))
        else:
            backs, by_corners, starts = (False, True), False, (0,)
        start = int(self.corners[0]) if len(self.corners) else 0
        far, line, corners = self._walk(start, False)
        best = None
        for back in backs:
            for s in starts:
                its_far, its, its_corners = other._walk(int(s), back)
                a, b = (np.r_[c, w[-1]] if by_corners else np.array([0, w[-1]]) for c, w in ((corners, far), (its_corners, its_far)))
                at = np.interp(far, a, b)
                to = np.stack([np.interp(at, its_far, its[:, k]) for k in (0, 1)], 1)
                off = float((((to - to.mean(0)) - (line - line.mean(0))) ** 2).sum())
                if best is None or off < best[0]:
                    best = off, a, b, its_far, its
        _, a, b, its_far, its = best
        on = self.far[np.arange(0, len(self.line), STEPS)]  # its points that are on the outline
        if self.closed:
            begin = (on - self.far[start]) % self.far[-1]
            ends = np.r_[begin[1:], begin[0]][:len(on) - 1]
            begin, ends = begin[:-1], np.where(ends[:len(on) - 1] < begin[:-1], self.far[-1], ends[:len(on) - 1])
        else:
            begin, ends = on[:-1], on[1:]
        put = lambda s: np.stack([np.interp(np.interp(s, a, b), its_far, its[:, k]) for k in (0, 1)], 1)  # noqa: E731
        p, q = put(begin), put(ends)
        u, v = put(begin + .32 * (ends - begin)), put(begin + .68 * (ends - begin))
        # The cubic that goes through these two as well.
        s, t = .32, .68
        m = np.array([[3 * s * (1 - s) ** 2, 3 * s * s * (1 - s)], [3 * t * (1 - t) ** 2, 3 * t * t * (1 - t)]])
        left = np.stack([w - (1 - x) ** 3 * p - x ** 3 * q for w, x in ((u, s), (v, t))], 1)
        inner = np.einsum("ij,njd->nid", np.linalg.inv(m), left)
        return np.r_[p[:1], np.concatenate([inner, q[:, None]], 1).reshape(-1, 2)][:len(self.points)]


def large(them: Sequence) -> int:
    """Which is the head's or the hair's own shape, on which the others lie."""
    return max(range(len(them)), key=lambda i: float(np.prod(np.ptp(them[i][2].points, axis=0))), default=0)


def small(them: Sequence) -> list[int]:
    return [k for k, (_, h, shape) in enumerate(them) if k != large(them) and picture_of(h) is None and np.sum(np.asarray(shape.verbs) == fb.PathVerb.MoveTo) == 1]


def back(mine: Sequence, between: Met, way: int) -> dict:
    """Where hair goes of which the other view has none that is drawn by itself, and what of it stands out of the head would be off that at once: back to its root,
    within the outline that both heads have where they change. For the nth of mine as `onto` gives it."""
    out = {}
    for k, (lies, _, shape) in enumerate(mine):
        half = between.half(lies.there(shape.points), way)
        if (goes := drawn_back(between.half(lies.there(all_along(shape.verbs, shape.points)), way), between.laid.outline)) is not None:
            root, small = goes
            out[k] = (small - 1) * (half - root) @ np.linalg.inv(lies.M).T
    return out


def onto(mine: Sequence, both: dict, between: Met, way: int, edges: Sequence[Met], near: float, hangs: bool) -> dict:
    """Where the parts of a drawing go that are drawn by themselves, which how the whole drawing goes doesn't say. What `both` views have (`pairs`) is halfway
    between the two. What only this one has, a nose of a line, the blush of a cheek on the far side, comes to lie in the outline that both have where they change, if
    it is no farther than `near` from that: seen from the side a nose is the edge of the face. A lock that hangs there goes back to its root. `edges`: whose
    outlines count; `hangs`: it is hair. Gives how far the points of the nth of mine are then from where they would be."""
    from scipy.spatial import cKDTree

    if not mine:
        return {}
    lines, out = [a for m in edges for a in m.laid.outline], {}
    edge = cKDTree(np.concatenate([np.concatenate([a + (np.roll(a, -1, 0) - a) * u for u in (0, .25, .5, .75)]) for a in lines])) if lines else None
    whole = mine[large(mine)]
    root = cKDTree(between.half(whole[0].there(all_along(whole[2].verbs, whole[2].points)), way)) if hangs else None
    for k in small(mine):
        lies, _, shape = mine[k]
        p = lies.there(shape.points)
        half = between.half(p, way)
        if k in both:
            own, its = both[k]
            to = (p + own.onto(its)) / 2
        elif edge is not None and np.median((far := edge.query(half))[0]) < near:
            to = edge.data[far[1]]
            if hangs:
                off, at = root.query(half)
                to = np.tile(root.data[at[off.argmin()]], (len(half), 1))
        else:
            continue
        out[k] = (to - half) @ np.linalg.inv(lies.M).T
    return out
