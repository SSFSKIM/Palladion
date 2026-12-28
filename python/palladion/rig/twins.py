"""The parts of a head that are drawn by themselves, an ear, its ring, a lock, a strand, the line of a nose, where two views of it change places.

What both views have goes from the one to the other by itself, whatever the skin or the hair about it does (`pairs`): its outline is halfway between the two, a corner
between corners. What only one of them has does not stay there half: it goes into the outline that both share, or a lock back to its root (`onto`)."""

from __future__ import annotations

from typing import Container, NamedTuple, Sequence

import numpy as np

from palladion.ir import schema_fb as fb

from .bend import cubics
from .meets import Lies, Met, Returning, drawn_back, looks
from .parts import all_along
from .sheet import _picture as picture_of

#: How far an outline turns at a corner, in radians, and in how many steps each of its curves is walked.
CORNER, STEPS = .6, 12


#: How unlike two parts may be that are one in two views (`pairs`): how far apart they are, in `near`, squared, and to that how far their colours are, in a tenth of all there is, squared, and no
#: more than `COLOUR`. What is of the very same colour may be farther off than what is not, and of two that are as near the one of the same colour is it.
UNLIKE, COLOUR = 3.0, 2.0


def pairs(mine: Sequence, theirs: Sequence, near: float, base: tuple[bool, bool] = (True, True)) -> dict[int, tuple]:
    """The parts that two views both draw by themselves: about as large, in about one colour, and about `near` to each other where the views change (`UNLIKE`). Of
    several that are alike all are as near to theirs together as they can be, so that the petals of a flower keep their order. `mine`, `theirs`: the paths of the two
    that go together, each its `Lies`, the path and its shape; `base`: whether the largest of either is what the others lie on, and none of them. For the nth of mine the two as they
    lie, and which of theirs that is."""
    from scipy.optimize import linear_sum_assignment

    a, b = ({k: Part.of(*them[k]) for k in small(them, on)} for them, on in zip((mine, theirs), base))

    def unlike(p: Part, q: Part) -> float:
        colour = np.abs(np.subtract(p.looks, q.looks)).max()
        if p.looks[3] != q.looks[3] or p.closed != q.closed or colour >= .3 or not .3 < q.size / max(p.size, 1e-9) < 3.4:
            return UNLIKE
        return min(float(((p.middle - q.middle) ** 2).sum()) / near ** 2 + min((colour / .1) ** 2, COLOUR), UNLIKE)

    far = np.array([[unlike(p, q) for q in b.values()] for p in a.values()]).reshape(len(a), len(b))
    i, j = list(a), list(b)
    return {i[k]: (a[i[k]], b[j[m]], j[m]) for k, m in zip(*linear_sum_assignment(far)) if far[k, m] < UNLIKE}


def whole_pairs(mine: Sequence[tuple], theirs: Sequence[tuple], near: float) -> list[tuple[int, int]]:
    """The same of stiff pieces, glasses, a pin, which go over whole: each its places where the views change, and how its largest path looks. One of the one is one of the other, or none: about as
    high, for as a head turns it gets narrower and no lower, and about where that is."""
    from scipy.optimize import linear_sum_assignment

    def unlike(p: np.ndarray, a: tuple, q: np.ndarray, b: tuple) -> float:
        (low, high), (its_low, its_high) = ((v.min(0), v.max(0)) for v in (p, q))
        wide, tall = np.maximum(its_high - its_low, 1e-9) / np.maximum(high - low, 1e-9)
        if not .3 < tall < 3.4 or not .1 < wide < 10:
            return UNLIKE
        colour = np.abs(np.subtract(a, b)).max()
        return min(float(((low + high - its_low - its_high) ** 2).sum()) / 4 / near ** 2 + min((colour / .1) ** 2, COLOUR), UNLIKE)

    far = np.array([[unlike(*p, *q) for q in theirs] for p in mine]).reshape(len(mine), len(theirs))
    return [(int(a), int(b)) for a, b in zip(*linear_sum_assignment(far)) if far[a, b] < UNLIKE]


def _walked(curves: np.ndarray, steps: int = STEPS) -> np.ndarray:
    """Places along cubics, `steps` on each."""
    t = np.linspace(0, 1, steps, endpoint=False)[:, None]
    a, b, c, d = (curves[:, k, None] for k in range(4))
    return np.r_[((1 - t) ** 3 * a + 3 * t * (1 - t) ** 2 * b + 3 * t * t * (1 - t) * c + t ** 3 * d).reshape(-1, 2), curves[-1:, 3]]


def through(p: np.ndarray, u: np.ndarray, v: np.ndarray, q: np.ndarray) -> np.ndarray:
    """Cubics from `p` to `q` that go through `u` and `v` at .32 and .68 of their way: cubics x 4 x how many numbers a place has."""
    s, t = .32, .68
    m = np.array([[3 * s * (1 - s) ** 2, 3 * s * s * (1 - s)], [3 * t * (1 - t) ** 2, 3 * t * t * (1 - t)]])
    left = np.stack([w - (1 - x) ** 3 * p - x ** 3 * q for w, x in ((u, s), (v, t))], 1)
    inner = np.einsum("ij,njd->nid", np.linalg.inv(m), left)
    return np.concatenate([p[:, None], inner, q[:, None]], 1)


class Part(NamedTuple):
    """A path where it lies. `line`: places along it, and `drawn` the same as it is drawn; `far`: how far along each is, `corners`: which of them are corners, or the
    ends of an open one."""

    points: np.ndarray
    line: np.ndarray
    drawn: np.ndarray
    far: np.ndarray
    corners: np.ndarray
    closed: bool
    looks: tuple

    @staticmethod
    def of(lies: Lies, h, shape) -> "Part":
        p = lies.there(shape.points)
        (curves, _), *more = cubics(shape.verbs, p)
        closed = len(more) == 0 and np.linalg.norm(curves[0, 0] - curves[-1, 3]) < 1e-3 * float(np.ptp(p, axis=0).max())
        line, drawn = _walked(curves), _walked(cubics(shape.verbs, shape.points)[0][0])
        on = np.arange(0, len(line), STEPS)
        way = np.diff(line, axis=0)
        first, last = way[on[:-1]], way[on[1:] - 1]
        before = np.roll(last, 1, axis=0)
        turn = np.abs(np.arctan2(before[:, 0] * first[:, 1] - before[:, 1] * first[:, 0], (before * first).sum(1)))
        corners = on[:-1][turn > CORNER] if closed else np.array([0, len(line) - 1])
        return Part(p, line, drawn, np.r_[0, np.cumsum(np.linalg.norm(way, axis=1))], corners, bool(closed), looks(h))

    @property
    def middle(self) -> np.ndarray:
        return (self.line.min(0) + self.line.max(0)) / 2

    @property
    def size(self) -> float:
        return float(np.ptp(self.line, axis=0).max())

    def _walk(self, start: int, back: bool) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """Its places from one of them on, all round if it is closed: how far each is along, where it is and as it is drawn, and how far along the corners are."""
        long, far, line = self.far[-1], self.far, np.c_[self.line, self.drawn]
        if self.closed:
            k = np.r_[np.arange(start, len(line) - 1), np.arange(0, start + 1)]
            far, line = np.where(k < start, far[k] + long, far[k]) - far[start], line[k]
            far[-1] = long
        turned = np.sort((self.far[self.corners] - self.far[start]) % long) if self.closed else np.array([0.0])
        return (long - far[::-1], line[::-1], np.sort((long - turned) % long)) if back else (far, line, turned)

    def _goes(self, other: "Part") -> tuple:
        """Where it is when it has the other's outline, and where that is in the other's drawing: as far along between the same corners, the way round and from where on the two are nearest. Told by
        how far along it is from the place at which it begins, which is the second."""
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
                off = float((((to - to.mean(0)) - (line[:, :2] - line[:, :2].mean(0))) ** 2).sum())
                if best is None or off < best[0]:
                    best = off, a, b, its_far, its
        _, a, b, its_far, its = best
        return lambda s: np.stack([np.interp(np.interp(s, a, b), its_far, v) for v in its.T], 1), start

    def along(self, other: "Part") -> tuple[np.ndarray, np.ndarray]:
        """As `onto`, of the places along its line."""
        put, start = self._goes(other)
        goes = put((self.far - self.far[start]) % self.far[-1] if self.closed else self.far)
        return goes[:, :2], goes[:, 2:]

    def onto(self, other: "Part") -> tuple[np.ndarray, np.ndarray]:
        """Where its points are when it has the other's outline, and where that is in the other's drawing."""
        put, start = self._goes(other)
        on = self.far[np.arange(0, len(self.line), STEPS)]  # its points that are on the outline
        if self.closed:
            begin = (on - self.far[start]) % self.far[-1]
            ends = np.r_[begin[1:], begin[0]][:len(on) - 1]
            begin, ends = begin[:-1], np.where(ends[:len(on) - 1] < begin[:-1], self.far[-1], ends[:len(on) - 1])
        else:
            begin, ends = on[:-1], on[1:]
        p, q = put(begin), put(ends)
        u, v = put(begin + .32 * (ends - begin)), put(begin + .68 * (ends - begin))
        out = through(p, u, v, q)
        out = np.r_[out[:1, 0], out[:, 1:].reshape(-1, 4)][:len(self.points)]
        return out[:, :2], out[:, 2:]


class Along:
    """What is known at places of a line, `told`, a row for each: anywhere else what it is at the nearest place of the line."""

    def __init__(self, line: np.ndarray, told: np.ndarray):
        self.line, self.told = np.asarray(line, float), np.asarray(told, float)
        self.cell = max(float(np.ptp(self.line, axis=0).max()), 1e-9) / 20

    def __call__(self, points) -> np.ndarray:
        p = np.asarray(points, float).reshape(-1, 2)
        a, way = self.line[:-1], np.diff(self.line, axis=0)
        u = np.clip(np.einsum("nkd,kd->nk", p[:, None] - a, way) / np.maximum((way * way).sum(1), 1e-18), 0, 1)
        k = np.square(p[:, None] - a - u[..., None] * way).sum(2).argmin(1)
        u = u[np.arange(len(p)), k, None]
        return (1 - u) * self.told[k] + u * self.told[k + 1]


def beside(own: Part, its: Part, lies: Lies, other: Lies) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """A part that goes into its like in another drawing, for a `Toward` of its own: places along it as it is drawn, how far from each the same place of the other drawing is, and how far that is,
    where the two change, from where this one has it."""
    to, same = own.along(its)
    return own.drawn, same - own.drawn, (to - other.there(same)) @ np.linalg.inv(lies.M).T


def large(them: Sequence) -> int:
    """Which is the head's or the hair's own shape, on which the others lie."""
    return max(range(len(them)), key=lambda i: float(np.prod(np.ptp(them[i][2].points, axis=0))), default=0)


def small(them: Sequence, base: bool = True) -> list[int]:
    """Which are parts by themselves. `base`: the largest is what the others lie on."""
    own = large(them) if base else None
    return [k for k, (_, h, shape) in enumerate(them) if k != own and picture_of(h) is None and np.sum(np.asarray(shape.verbs) == fb.PathVerb.MoveTo) == 1]


def _along_all(lines: Sequence[np.ndarray]):
    """All along closed lines, to find the nearest of."""
    from scipy.spatial import cKDTree

    return cKDTree(np.concatenate([np.concatenate([a + (np.roll(a, -1, 0) - a) * u for u in (0, .25, .5, .75)]) for a in lines]))


def nearest(outline: Sequence[np.ndarray], places: np.ndarray) -> np.ndarray:
    """Where on closed lines each of the places is nearest."""
    edge = _along_all(outline)
    return edge.data[edge.query(places)[1]]


def back(mine: Sequence, goes: Returning, skins: Sequence[Lies], between: Met, way: int) -> None:
    """Has hair of which the other view has none, and that is drawn by itself, go back each path to its own root, within the outline that both heads have where they
    change: what of it stood out would be off that at once. The numbers of the paths are as `onto` has them; `skins` as `meets.returning`."""
    for k, (lies, _, shape) in enumerate(mine):
        if (within := drawn_back(between.half(lies.there(all_along(shape.verbs, shape.points)), way), between.laid.outline)) is not None:
            goes.put(k, shape.points, skins, between, way, within)


def onto(mine: Sequence, both: Container[int], between: Met, way: int, edges: Sequence[Met], near: float, hangs: bool, base: bool = True) -> dict:
    """Where the parts of a drawing go that are drawn by themselves, which how the whole drawing goes doesn't say. What `both` views have (`pairs`) is halfway
    between the two (`meets.Toward.put`). What only this one has, a nose of a line, the blush of a cheek on the far side, comes to lie in the outline that both have where they change, if
    it is no farther than `near` from that: seen from the side a nose is the edge of the face. A lock that hangs there goes back to its root. `edges`: whose
    outlines count; `hangs`: it is hair, and has roots on what it lies on, if there is any (`base`). Gives how far the points of the nth of mine that has no like are then from where they would be."""
    from scipy.spatial import cKDTree

    if not mine:
        return {}
    lines, out = [a for m in edges for a in m.laid.outline], {}
    edge = _along_all(lines) if lines else None
    whole, hangs = mine[large(mine)], hangs and base
    root = cKDTree(between.half(whole[0].there(all_along(whole[2].verbs, whole[2].points)), way)) if hangs else None
    for k in (k for k in small(mine, base) if k not in both):
        lies, _, shape = mine[k]
        half = between.half(lies.there(shape.points), way)
        if edge is not None and np.median((far := edge.query(half))[0]) < near:
            to = edge.data[far[1]]
            if hangs:
                off, at = root.query(half)
                to = np.tile(root.data[at[off.argmin()]], (len(half), 1))
        else:
            continue
        out[k] = (to - half) @ np.linalg.inv(lies.M).T
    return out
