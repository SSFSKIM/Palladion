"""A drawing bent by named marks: the smoothest map of the plane that takes each mark where it is put, applied to curves
and not only to their points.

The map is a thin-plate spline through the marks: a point at rest p goes to p + sum of w_k(p) d_k, d_k how far mark k has
moved and w_k(p) a weight that only the marks' places at rest decide. So a bent outline is a constant matrix times the
marks' moves, which is what the core's `LinearPath` draws.

A curve's control points moved one by one don't give the bent curve. Here every curve becomes cubics, each end goes where
the map takes it, and each handle follows the map's slope at its own end: a cubic so made agrees with the true bent curve
in place and direction at both ends, joints that were smooth stay smooth exactly, and what is left between the ends falls
with the fourth power of the piece's length. `bendable` cuts a curve, once and at rest, into as many equal parts of its
parameter as keep that error under a tolerance for marks moved as far as `reach`."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Callable, Mapping, Sequence

import numpy as np

from palladion.core import LinearPath, Tracker
from palladion.core.linear import AT_REST, outline_columns
from palladion.ir import schema_fb as fb

_V = fb.PathVerb
#: A tenth of a pixel of a 4K frame of the usual height, 8 units over 2160 lines.
TOLERANCE = 0.1 * 8 / 2160
#: At most this many pieces of one curve: beyond it the marks stand closer together than the drawing can follow.
MOST = 64
#: A curve that would be cut into more equal pieces than this is halved first, so often at the most.
MANY, HALVED = 32, 3
#: Where along a piece the error is looked at.
_AT = np.array([.2, .35, .5, .65, .8])


class Marks:
    """Named places on a drawing at rest. `loose` above 0 lets the drawing miss a mark a little and stay smoother."""

    def __init__(self, rest: Mapping[str, Sequence[float]], *, loose: float = 0.0):
        if len(rest) < 1:
            raise ValueError("marks: give at least one named place")
        self.names = tuple(rest)
        self.rest = np.array([tuple(rest[n])[:2] for n in self.names], dtype=np.float64)
        if not np.all(np.isfinite(self.rest)):
            raise ValueError("a mark's place is two finite numbers")
        n = len(self.rest)
        apart = np.linalg.norm(self.rest[:, None] - self.rest[None], axis=-1) + np.where(np.eye(n), np.inf, 0)
        if n > 1 and not apart.min() > 1e-9 * max(1.0, np.abs(self.rest).max()):
            a, b = np.unravel_index(np.argmin(apart), apart.shape)
            raise ValueError(f"the marks {self.names[a]!r} and {self.names[b]!r} stand on one place")
        #: How far the marks lie from their middle, in the root mean square; 1 with one mark.
        self.spread = float(np.sqrt(((self.rest - self.rest.mean(axis=0)) ** 2).sum(1).mean())) if n > 1 else 1.0
        self._centre = self.rest.mean(axis=0)
        self._scale = 1 / self.spread
        q = (self.rest - self._centre) * self._scale
        # One mark carries the drawing along; marks on one line stretch and slant it; three apart take any map of the plane.
        across = np.linalg.matrix_rank(q, tol=1e-6) if n > 1 else 0
        self._q = q
        self._plane = {0: np.zeros((0, 2)), 1: np.linalg.svd(q)[2][:1], 2: np.eye(2)}[int(across)]
        flat = np.c_[np.ones(n), q @ self._plane.T]
        k = flat.shape[1]
        block = np.block([[_u(_r2(q, q)) + loose * np.eye(n), flat], [flat.T, np.zeros((k, k))]])
        self._solve = np.linalg.inv(block)[:, :n]

    def __len__(self) -> int:
        return len(self.names)

    def weights(self, points) -> np.ndarray:
        """One row a point, one column a mark. Each row adds up to 1: marks that all move alike carry the drawing."""
        z = self._local(points)
        return np.c_[_u(_r2(z, self._q)), np.ones(len(z)), z @ self._plane.T] @ self._solve

    def slopes(self, points) -> np.ndarray:
        """How the weights change along x and along y: points x 2 x marks."""
        z = self._local(points)
        r2 = _r2(z, self._q)
        bend = (z[:, None] - self._q[None]) * (np.log(np.maximum(r2, 1e-300)) + 1)[..., None]  # of r^2 log(r^2) / 2
        flat = np.broadcast_to(np.c_[np.zeros(len(self._plane.T)), self._plane.T], (len(z), 2, 1 + len(self._plane)))
        return np.concatenate([bend.transpose(0, 2, 1), flat], axis=2) @ self._solve * self._scale

    def bent(self, points, moves) -> np.ndarray:
        """Points where the map takes them, the marks moved by `moves` (marks x 2)."""
        p = np.asarray(points, dtype=np.float64).reshape(-1, 2)
        return p + self.weights(p) @ np.asarray(moves, dtype=np.float64)

    def _local(self, points) -> np.ndarray:
        return (np.asarray(points, dtype=np.float64).reshape(-1, 2) - self._centre) * self._scale


def _r2(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    return ((a[:, None] - b[None]) ** 2).sum(-1)


def _u(r2: np.ndarray) -> np.ndarray:
    return np.where(r2 > 0, r2 * np.log(np.maximum(r2, 1e-300)), 0) / 2


@dataclass(frozen=True)
class Bendable:
    """An outline ready to bend: cubics alone (and its moves and closes), their points at rest, how many pieces each of
    the author's curves became, and each point's weights, a row a point. `cuts`: where on its curve each piece begins and ends.
    None: they are equal parts of its parameter; otherwise it goes over a hinge, and there are more of them there."""

    verbs: np.ndarray
    points: np.ndarray
    pieces: np.ndarray
    weights: np.ndarray
    cuts: np.ndarray | None = None

    def bent(self, moves) -> np.ndarray:
        return self.points + self.weights @ np.asarray(moves, dtype=np.float64)

    def path(self, moves: Sequence[tuple], **kw) -> LinearPath:
        """The core's node: `moves` one (x, y) a mark, numbers or expressions, 0 where it stands at rest."""
        return LinearPath(self.verbs, [(outline_columns(self.points), AT_REST), (self.weights.astype(np.float32), moves)],
                          pieces=self.pieces, **kw)


def once(values: Sequence[tuple], keep: Callable[[Tracker], object], key: str) -> list[tuple]:
    """The same values by way of trackers, which `keep` puts into the scene: what many outlines take is worked out once a frame.
    A pair of plain numbers stays as it is."""
    out = []
    for i, (x, y) in enumerate(values):
        if not isinstance(x, (int, float)) or not isinstance(y, (int, float)):
            t = Tracker(key=f"{key} {i}")
            t.value = (x, y)
            keep(t)
            x, y = t.read("value", 0), t.read("value", 1)
        out.append((x, y))
    return out


def cubics(verbs, points) -> list[tuple[np.ndarray, bool]]:
    """Each subpath as its cubics (n x 4 x 2) and whether it closes. A line and a quadratic become the cubic that is the
    same curve; the line a close draws, where the ends are apart, is written out."""
    p, out, at = np.asarray(points, dtype=np.float64), [], 0
    p = p if p.ndim == 2 else p.reshape(-1, 2)  # a width beside each point goes along (`widths_cut`)
    here = start = None
    curves: list = []

    def done(closed: bool) -> None:
        nonlocal curves
        if curves or here is not None:
            out.append((np.array(curves, dtype=np.float64).reshape(-1, 4, p.shape[1]) if curves else np.array([[start] * 4]), closed))
        curves = []

    def line(a, b):
        return a, (a + a + b) / 3, (a + b + b) / 3, b

    for v in verbs:
        if v == _V.MoveTo:
            if curves:
                done(False)
            here = start = p[at]
            at += 1
        elif v == _V.LineTo:
            curves.append(line(here, p[at]))
            here, at = p[at], at + 1
        elif v == _V.QuadTo:
            a, q, b = here, p[at], p[at + 1]
            curves.append((a, (a + 2 * q) / 3, (b + 2 * q) / 3, b))
            here, at = b, at + 2
        elif v == _V.CubicTo:
            curves.append((here, *p[at:at + 3]))
            here, at = p[at + 2], at + 3
        else:
            if np.any(here != start):
                near = np.all(np.abs(start - here) <= 1e-6 + 1e-5 * np.abs(here))
                if near and curves:  # one point up to rounding, as a trim and a stroke take it: made one
                    curves[-1] = (*curves[-1][:3], start)
                else:
                    curves.append(line(here, start))
            done(True)
            here = start
    if curves:
        done(False)
    return out


def _piece(c: np.ndarray, a: np.ndarray, b: np.ndarray) -> np.ndarray:
    """The parts [a, b] of the cubics `c` (n x 4 x 2), as cubics."""
    def at(t, k):  # de Casteljau, `k` the parameters of the three steps
        q = c
        for s in k(t):
            q = q[:, :-1] + (q[:, 1:] - q[:, :-1]) * s[:, None, None]
        return q[:, 0]
    return np.stack([at(None, lambda _: (a, a, a)), at(None, lambda _: (a, a, b)), at(None, lambda _: (a, b, b)),
                     at(None, lambda _: (b, b, b))], axis=1)


def _parts(n: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """For curves cut into n equal parts of their parameter each: the curve of each part, and where on it the part begins and ends."""
    which = np.repeat(np.arange(len(n)), n)
    j = np.arange(len(which)) - np.repeat(np.cumsum(n) - n, n)
    return which, np.stack([j / n[which], (j + 1) / n[which]], axis=1) if len(which) else np.zeros((0, 2))


def _cut(c: np.ndarray, which: np.ndarray, at: np.ndarray) -> np.ndarray:
    """The parts `at` of the cubics `which`, all of each one after the other, their ends shared bit for bit."""
    out = _piece(c[which], at[:, 0], at[:, 1])
    first, last = np.r_[True, which[1:] != which[:-1]][:len(which)], np.r_[which[1:] != which[:-1], True][:len(which)]
    out[first, 0], out[last, 3] = c[which[first], 0], c[which[last], 3]
    out[1:][~first[1:], 0] = out[:-1][~first[1:], 3]
    return out


def _rows(marks: Marks, c: np.ndarray) -> np.ndarray:
    """The weights of the cubics' four points: an end's own, a handle's by the slope at its own end."""
    n = len(c)
    ends = np.concatenate([c[:, 0], c[:, 3]])
    w, s = marks.weights(ends), marks.slopes(ends)
    offsets = np.concatenate([c[:, 1] - c[:, 0], c[:, 2] - c[:, 3]])
    h = w + np.einsum("nd,ndk->nk", offsets, s)
    return np.stack([w[:n], h[:n], h[n:], w[n:]], axis=1)


def _error(marks: Marks, c: np.ndarray, reach: float, moves: Sequence[np.ndarray] | None) -> np.ndarray:
    """For each cubic, the most that a bend misses the true bent curve by: under each of `moves`, or for marks that move by
    `reach` at most, the sum over the marks of how far the cubic of a weight is from that weight along the curve."""
    basis = np.stack([(1 - _AT) ** 3, 3 * _AT * (1 - _AT) ** 2, 3 * _AT ** 2 * (1 - _AT), _AT ** 3], axis=1)
    on = np.einsum("tk,nkd->ntd", basis, c).reshape(-1, 2)
    true = marks.weights(on).reshape(len(c), len(_AT), -1)
    made = np.einsum("tk,nkm->ntm", basis, _rows(marks, c))
    off = true - made
    if moves is None:
        return np.abs(off).sum(-1).max(1) * reach
    if not len(moves):
        return np.zeros(len(c))
    return np.max([np.linalg.norm(off @ m, axis=-1).max(1) for m in moves], axis=0)


def _count(marks: Marks, curves: np.ndarray, reach: float, moves: Sequence[np.ndarray] | None, tolerance: float, most: int) -> np.ndarray:
    """Into how many equal parts each of the cubics is cut, `most` at the most."""
    n = np.ones(len(curves), dtype=int)
    left = np.flatnonzero(np.any(curves != curves[:, :1], axis=(1, 2)))  # but for points
    for _ in range(8):  # an error falls with the fourth power of the count: two or three rounds settle it
        if not len(left):
            break
        e = np.maximum.reduceat(_error(marks, _cut(curves[left], *_parts(n[left])), reach, moves), np.r_[0, np.cumsum(n[left])[:-1]])
        more = (e > tolerance) & (n[left] < most)
        left, e = left[more], e[more]
        n[left] = np.clip(np.ceil(n[left] * (e / tolerance) ** .25 * 1.02).astype(int), n[left] + 1, most)
    return n


def bendable(verbs, points, marks: Marks, *, reach: float | None = None, moves: Sequence[np.ndarray] | None = None,
             tolerance: float = TOLERANCE) -> Bendable:
    """The outline ready to bend by `marks`: no curve of it misses the true bent one by more than `tolerance` while no mark
    has moved farther than `reach` (a quarter of the marks' spread unless given: about as far as a drawing bends well, and a
    longer reach costs little, the pieces growing with its fourth root); or, where it is known how the marks move, under
    each of `moves` (marks x 2), which takes fewer pieces. A chain, and what goes from one way of bending to another, have
    no such distance and need `moves`."""
    return bendables([(verbs, points)], marks, reach=reach, moves=moves, tolerance=tolerance)[0]


def widths_cut(verbs, points, widths, shape: Bendable) -> np.ndarray:
    """A stroke's widths at the points an outline has once its curves were cut as `shape` has them."""
    out, at, done = [], 0, 0
    for (c, _), (flat, _) in zip(cubics(verbs, np.column_stack([points, widths])), cubics(verbs, points)):
        c = c[:len(flat)]  # one that comes back to its start with another width is closed there
        which, parts = _parts(np.asarray(shape.pieces[at:at + len(c)], int))
        cut = _cut(c, which, parts if shape.cuts is None else shape.cuts[done:done + len(which)])
        at, done = at + len(c), done + len(which)
        out += [cut[:1, 0, 2], cut[:, 1:, 2].reshape(-1)]
    return np.concatenate(out).astype(np.float32)


def as_drawn(points: np.ndarray, shape: Bendable, outline: np.ndarray, goes: np.ndarray) -> np.ndarray:
    """How far the `points` of curves go, four each, that were cut as `shape` into an `outline` whose points go `goes`: the ends as that has them, and the handles so
    that the curve is as near to all of its pieces as one can be."""
    pieces, four = np.asarray(shape.pieces, int), four_of(shape.verbs).reshape(-1, 4)
    last = np.cumsum(pieces) - 1
    first, of = last - pieces + 1, np.repeat(np.arange(len(pieces)), pieces)
    s = np.linspace(0, 1, 8)[1:-1]
    basis = lambda t: np.stack([(1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3], -1)  # noqa: E731
    a, b = (_parts(pieces)[1] if shape.cuts is None else shape.cuts).T
    on, wide = basis(a[:, None] + s * (b - a)[:, None]), (b - a)[:, None, None]  # places on each piece, along the curve it is of
    ends = np.stack([goes[four[first, 0]], goes[four[last, 3]]], 1)
    left = basis(s) @ goes[four] - on[:, :, [0, 3]] @ ends[of]
    normal, right = np.zeros((len(pieces), 2, 2)), np.zeros((len(pieces), 2, 2))
    inner = on[:, :, 1:3]
    np.add.at(normal, of, wide * inner.transpose(0, 2, 1) @ inner)
    np.add.at(right, of, wide * inner.transpose(0, 2, 1) @ left)
    out = np.concatenate([ends[:, :1], np.linalg.solve(normal, right), ends[:, 1:]], axis=1)
    quads = np.asarray(points, float).reshape(-1, 4, 2)
    if len(quads) == len(pieces):
        return out.reshape(-1, 2)
    # One that only closes the outline may be in the one and not in the other.
    at = np.concatenate([outline[four[first, 0]], outline[four[last, 3]]], axis=1)
    return out[[int(np.abs(at - (*q[0], *q[3])).sum(1).argmin()) for q in quads]].reshape(-1, 2)


def four_of(verbs) -> np.ndarray:
    """Which points of an outline of cubics are the four of each."""
    out, at = [], 0
    for v in verbs:
        if v == _V.CubicTo:
            out += range(at - 1, at + 3)
            at += 3
        elif v == _V.MoveTo:
            at += 1
    return np.array(out, int)


def bendables(outlines: Sequence[tuple], marks: Marks, *, reach: float | None = None, moves: Sequence[np.ndarray] | None = None,
              tolerance: float = TOLERANCE) -> list[Bendable]:
    """`bendable` of many outlines, (verbs, points) each, worked out together, which takes far less time than one by one."""
    if reach is None and moves is None and not hasattr(marks, "spread"):
        raise ValueError(f"bendable: a {type(marks).__name__} is cut for the poses it will take: give some of them as `moves`, "
                         f"each from its `moved(...)`" + (", or `chain.poses()`" if hasattr(marks, "poses") else ""))
    if reach is None:
        reach = marks.spread / 4 if moves is None else 0.0
    parts = [cubics(verbs, points) for verbs, points in outlines]
    curves = [c for part in parts for c, _ in part]
    if not curves:
        return [Bendable(np.zeros(0, np.uint8), np.zeros((0, 2)), np.zeros(0, np.uint32), np.zeros((0, len(marks))), np.zeros((0, 2))) for _ in parts]
    drawn = np.concatenate(curves)
    # First at the ends of what bends in a short way, or a long edge would have as few pieces there as anywhere.
    crossing = getattr(marks, "crossing", None)
    of, at = crossing(drawn) if crossing is not None else (np.zeros(0, int), np.zeros(0))
    owner, start = (v[o] for o in [np.lexsort((np.r_[np.zeros(len(drawn)), at], np.r_[np.arange(len(drawn)), of]))]
                    for v in (np.r_[np.arange(len(drawn)), of], np.r_[np.zeros(len(drawn)), at]))
    span = np.stack([start, np.where(np.r_[owner[1:] == owner[:-1], False], np.r_[start[1:], 1.0], 1.0)], axis=1)
    n = np.zeros(len(span), dtype=int)
    for halved in range(HALVED + 1):  # one that bends sharply at one place has many pieces there and few elsewhere
        whole, new = _cut(drawn, owner, span), n == 0
        n[new] = _count(marks, whole[new], reach, moves, tolerance, MANY + 1 if halved < HALVED else MOST)
        if halved == HALVED or not (sharp := n > MANY).any():
            break
        halves = np.repeat(np.arange(len(n)), 1 + sharp)
        second = np.r_[False, halves[1:] == halves[:-1]]
        middle, span, owner = span.mean(1)[halves], span[halves], owner[halves]
        span[:, 0], span[:, 1] = np.where(second, middle, span[:, 0]), np.where(sharp[halves] & ~second, middle, span[:, 1])
        n = np.where(sharp, 0, n)[halves]
    which, part_of = _parts(n)
    cut = _cut(whole, which, part_of)
    cuts = span[which, :1] + part_of * (span[which, 1:] - span[which, :1])
    n = np.bincount(owner, n, len(drawn)).astype(int)
    rows, ends = _rows(marks, cut), np.r_[0, np.cumsum(n)]
    out, at = [], 0
    for part in parts:
        verbs, points, pieces, weights = [np.zeros(0, np.uint8)], [np.zeros((0, 2))], [np.zeros(0, np.uint32)], [np.zeros((0, len(marks)))]
        begins = at
        for c, closed in part:
            own, r = slice(ends[at], ends[at + len(c)]), n[at:at + len(c)]
            at += len(c)
            p, w = cut[own], rows[own]
            verbs.append(np.r_[_V.MoveTo, np.full(len(p), _V.CubicTo), [_V.Close] * closed].astype(np.uint8))
            points += [p[:1, 0], p[:, 1:].reshape(-1, 2)]
            weights += [w[:1, 0], w[:, 1:].reshape(3 * len(w), len(marks))]  # of no marks too
            pieces.append(r.astype(np.uint32))
        out.append(Bendable(*map(np.concatenate, (verbs, points, pieces, weights)), cuts[ends[begins]:ends[at]]))
    return out
