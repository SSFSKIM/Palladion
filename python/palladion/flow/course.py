"""Where what flows stands: the formulas and tables under `Flow` (C3).

**Three tables.** `track` has the ways as samples that are even in the time they take, each with its place and the way it goes
there, in the coordinates of the path's own node; `ways` has a row for each way: where its samples begin, how long it is, how
far has been gone on it, and the path's transform; `rows` has a row for each thing. A thing's place is a formula of its row, so
the engine works out ten thousand of them from one number that changes.

**How far has been gone** is one tracker, `gone`, the sum of the speed over the film's time (`settle`): a number of the scene's
time, so that a frame drawn alone has it. Along a way it counts in the way's own measure: scene units where the line was made,
times as slow as `speed` or `width` say of a place. That measure is what makes a speed by place exact without a sum of its own,
since what goes by it goes evenly.

**A line that changes** keeps its measure's shares: a thing stays at its share of the way, and the rate at which it goes on is
divided by how much longer the line is now, so the speed stays what was said and nothing jumps. A move, a turn and a size of
the path are its node's transform. Where its shape or the width follows a value, `track` holds formulas and each thing finds
its place by going along the line's pieces (`_searched`)."""

from __future__ import annotations

import math
from dataclasses import replace

import numpy as np

from palladion import expr as X
from palladion.core import tables as T
from palladion.expr import Expr, Op
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold, is_expr
from palladion.rows import Rows

from .ways import Way, _refuse, starts

FINE = .01  # scene units from one sample of a way to the next
_SAMPLES = 64, 4096  # of a way, at least and at most
_CHORDS = 32  # by which the length of a way is known when its path is turned and sized


def even(x: np.ndarray, y: np.ndarray, at: np.ndarray) -> np.ndarray:
    """`y` by rows, known at the ascending `x`, at the places `at`."""
    return np.column_stack([np.interp(at, x, c) for c in np.asarray(y, float).reshape(len(x), -1).T])


def _unit(v: np.ndarray) -> np.ndarray:
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-300)


class Spot:
    """A place of the line, as the functions that say something of a place are given it: `share`, 0 at the start and 1 at the
    end, `distance` in scene units from the start, and `place`, the point."""

    def __init__(self, share, distance, place):
        self.share, self.distance = share, distance
        from palladion.mobject.values import point

        self.place = point(list(place)) if any(is_expr(v) for v in place) else np.array([float(v) for v in place])


class Track:
    """One way, measured: `length` in its measure, `long` in scene units, and its samples' columns."""

    def __init__(self, way: Way, rate, apart, half, reach: float, solid: bool, samples: int | None = None):
        """`rate(share, distance, place)`: how much slower than at the start it goes there, an array; `half`: half the width,
        the same, or None, and `apart` what is no width's of the rate; `reach`: how far before and behind a thing's middle its
        ends are."""
        self.way = way
        base = way.base
        p = way.points if way.points is not None else _made(way)
        there = p if not np.isfinite(base).all() else p @ base[:, :3].T + base[:, 3]
        s = np.r_[0.0, np.cumsum(np.linalg.norm(np.diff(there, axis=0), axis=1))]
        self.long = float(s[-1])
        if not self.long > 0:
            _refuse(f"{way.said} has no length to go along.")
        n = self.samples = samples or (int(np.clip(math.ceil(self.long / FINE), *_SAMPLES)) if way.formula is None else way.knots)
        fine = np.unique(np.r_[s, np.linspace(0, self.long, 4 * n + 1)])
        fine = fine[np.r_[True, np.diff(fine) > 1e-12 * self.long]]
        at = even(s, there, fine)
        slow = np.broadcast_to(np.asarray(rate(fine / self.long, fine, at), float), fine.shape)
        if not np.isfinite(slow).all() or not (slow > 0).all():
            k = int(np.flatnonzero(~(np.isfinite(slow) & (slow > 0)))[0])
            _refuse(f"what flows along {way.said} comes to a place that it does not pass: at {fine[k]:.3g} from its start its speed is "
                    "0, turns round or is not finite.", "A speed by place has one sign everywhere; to stop all of them, `flow.set(speed=0)`.")
        t = np.r_[0.0, np.cumsum(np.diff(fine) * (slow[1:] + slow[:-1]) / 2)]
        self.length = float(t[-1])
        far = np.interp(np.linspace(0, self.length, n + 1), t, fine)  # of each sample, in scene units
        if way.formula is not None:  # its samples are even in its own parameter, whatever its shape
            far = np.linspace(0, len(there) - 1, n + 1)
            far = np.interp(far, np.arange(len(s)), s)
        self.distance, self.share = far, far / self.long
        self.slow = np.interp(far, fine, slow)
        self.apart = np.broadcast_to(np.asarray(apart(self.share, far, even(s, there, far)), float), far.shape).copy()
        self.place = even(s, p, far)
        there_ = even(s, there, far)
        ahead, up = self._ahead(s, there, far, reach), None
        inverse = np.linalg.inv(base[:, :3]) if np.isfinite(base).all() and abs(np.linalg.det(base[:, :3])) > 1e-12 else np.eye(3)
        self.ahead = ahead @ inverse.T
        if solid:
            up = _up(ahead, way.closed)
            self.up = up @ inverse.T
        self.there = there_
        self.slowest = float((1 / slow).min())  # the least way gone for one of the measure
        wall = None if half is None else np.broadcast_to(np.asarray(half(fine / self.long, fine, at), float), fine.shape)
        self.fine, self.half = (t, fine, slow, wall), None if wall is None else np.interp(far, fine, wall)

    def _ahead(self, s, there, far, reach: float) -> np.ndarray:
        """The direction in which a rigid thing stands whose two ends, `reach` before and behind its middle, are on the line."""
        long, reach = self.long, min(max(reach, self.long / self.samples), self.long / 4)

        def on(x):
            if self.way.closed:
                return even(s, there, np.mod(x, long))
            q = even(s, there, np.clip(x, 0, long))
            q += np.maximum(-x, 0)[:, None] * -_unit(there[1] - there[0]) + np.maximum(x - long, 0)[:, None] * _unit(there[-1] - there[-2])
            return q

        d = on(far + reach) - on(far - reach)
        flat = np.linalg.norm(d, axis=1) < 1e-6 * reach
        if flat.any():  # it goes back on itself there: as it goes on
            d[flat] = (on(far + 1e-3 * long) - on(far))[flat]
        return _unit(d)


def _made(way: Way) -> np.ndarray:
    """The points of a way that changes, as the scene starts; a straight stand-in where only the engine knows them."""
    u = np.linspace(0, 1, 8 * way.knots + 1)
    got = starts(way.formula(X.param(0)), [u])
    if got is None or not all(np.isfinite(g).all() for g in got):
        return np.column_stack((u, 0 * u, 0 * u))
    return np.column_stack([np.broadcast_to(g, u.shape) for g in got])


def _up(ahead: np.ndarray, closed: bool) -> np.ndarray:
    """What is up for a thing that goes along: its top stays up as the scene's does, on a line that never goes straight up or
    down; on one that does it turns about the line as little as it can, and comes back as it began where the line is closed."""
    z = np.array([0.0, 0.0, 1.0])
    if np.abs(ahead[:, 2]).max() < .985:
        return _unit(z - ahead[:, 2:] * ahead)
    k = int(np.argmin(np.abs(ahead[0])))
    first = z if abs(ahead[0, 2]) < .9 else np.eye(3)[k]
    up = np.empty_like(ahead)
    up[0] = _unit(first - ahead[0] @ first * ahead[0])
    for i in range(1, len(ahead)):  # carried from each to the next by the turn between them
        a, b, u = ahead[i - 1], ahead[i], up[i - 1]
        c = 1 + a @ b
        v = np.cross(a, b)
        u = u + np.cross(v, u) + np.cross(v, np.cross(v, u)) / c if c > 1e-6 else u
        up[i] = _unit(u - b @ u * b)
    if closed:
        a, u, w = ahead[-1], up[0], up[-1]
        twist = math.atan2(np.cross(w, u) @ a, w @ u) * np.linspace(0, 1, len(up))
        side = np.cross(ahead, up)
        up = np.cos(twist)[:, None] * up + np.sin(twist)[:, None] * side
    return up


# -- a node's transform in a formula ------------------------------------------------------------------------------------------
def world(node) -> list[list]:
    """The world transform of a node at each moment, 3 by 4, or where the scene's own coordinates are meant the identity."""
    if node is None:
        return np.eye(3, 4).tolist()
    return [[node.read_world(4 * c + r) for c in range(4)] for r in range(3)]


def grown(track: Track, M) -> Expr | float:
    """How much longer the way is under the transform `M` than it was when it was made: 1 where nothing has sized it."""
    p = track.there if not np.isfinite(track.way.base).all() else track.place
    k = np.unique(np.linspace(0, len(p) - 1, _CHORDS + 1).astype(int))
    d = np.diff(p[k], axis=0)
    base = track.way.base
    was = d if not np.isfinite(base).all() else d @ base[:, :3].T
    long = float(np.linalg.norm(was, axis=1).sum())
    G = [[_dot([M[r][i] for r in range(3)], [M[r][j] for r in range(3)]) for j in range(3)] for i in range(3)]
    total = 0.0
    ways, weight = _alike(d)
    for (x, y, z), w in zip(ways.tolist(), weight.tolist(), strict=True):
        sq = 0.0
        for g, c in ((G[0][0], x * x), (G[1][1], y * y), (G[2][2], z * z), (G[0][1], 2 * x * y), (G[0][2], 2 * x * z), (G[1][2], 2 * y * z)):
            if c:
                sq = sq + c * g
        total = total + w * X.sqrt(sq)
    return fold(X.lift(total) / long)


def _alike(d: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """The directions of `d`, those that are the same or opposite taken together, and how long each is in all."""
    long = np.linalg.norm(d, axis=1)
    d, long = d[long > 0], long[long > 0]
    u = d / long[:, None]
    u *= np.where(u[np.arange(len(u)), np.argmax(np.abs(u) > 1e-9, axis=1)] < 0, -1, 1)[:, None]
    _, first, which = np.unique(np.round(u, 9), axis=0, return_index=True, return_inverse=True)
    return u[first], np.bincount(which.reshape(-1), long)


def _dot(a, b):
    total = 0.0
    for x, y in zip(a, b, strict=True):
        x, y = fold(x), fold(y)
        if (is_expr(x) or x != 0) and (is_expr(y) or y != 0):
            total = total + x * y
    return total


# -- a table's columns, said again ----------------------------------------------------------------------------------------------
def put(rows: Rows, name: str, *, values=None, formula=None) -> None:
    """Gives a column of `rows` other values or another formula, which it may not have yet; what reads it reads that from then on."""
    table = rows.table
    k = next((i for i, c in enumerate(table.columns) if c.name == name), None)
    if k is None:
        table.formula(name, formula)
        return
    c = table.columns[k]
    if values is not None:
        a = T._frozen(np.asarray(values).reshape(table.rows, -1), None, f"column {name!r}")
        c = replace(c, values=a, formula=None, width=a.shape[1])
    else:
        f = tuple(X.lift(v) for v in formula)
        c = replace(c, values=None, formula=f, width=len(f))
    table.columns = (*table.columns[:k], c, *table.columns[k + 1:])


def under(exprs, memo: dict) -> tuple:
    """Expressions with what they read of the objects and tables that `memo` has copies of, by id, read of the copies."""
    from palladion.mobject.copying import read_in_copy

    roots, done = X.replace_leaves(exprs, read_in_copy(memo)), {}
    stack = [(e, False) for e in roots]
    while stack:
        e, ready = stack.pop()
        if id(e) in done:
            continue
        if not ready:
            stack.append((e, True))
            stack.extend((a, False) for a in e.args)
            continue
        args, owner = tuple(done[id(a)] for a in e.args), e.owner
        if e.op == Op.Column and (new := memo.get(id(owner.table))) is not None:
            owner = replace(owner, table=new)
        same = owner is e.owner and all(a is b for a, b in zip(args, e.args, strict=True))
        done[id(e)] = e if same else Expr(e.op, e.type, args, e.value, e.index, owner)
    return tuple(done[id(r)] for r in roots)


__all__ = ["Spot", "Track", "ValueTracker", "grown", "put", "under", "world"]
