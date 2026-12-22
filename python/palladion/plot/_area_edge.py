"""Where the edge of an area needs its vertices so that it is the curve that is drawn.

`get_area` takes its vertices where Manim samples the plot, ten to a tick. That is close to most
curves; one that ripples finely, or has a corner, leaves the edge between two of them. Here the edge
is compared with the curve, `KEPT` units being close enough to keep the vertices as they are, and is
else taken at inputs so chosen that no chord between two is further than `FINE` from the curve.
A plot that is filled itself is drawn by the engine, exactly, but in pieces where its formula jumps, each
filled on its own: `check_fill` refuses one whose pieces join to another shape than these.

A curve or bounds that follow values are compared once the timeline is written, over all the values
the clips take them to (`MovingRegion._settle_form`), and take one set of inputs for all of these: an
input is a number, or where the bounds pass over each other a share of the way between them."""

from __future__ import annotations

import math
from dataclasses import dataclass
from typing import Callable

import numpy as np

from palladion import expr as X
from palladion.core import Tracker
from palladion.expr import Expr
from palladion.ir.schema_fb import ExprOp as Op

KEPT = .005          # units: an edge nearer the curve than this is it (two thirds of a pixel at 1080p)
FINE = .0015         # and as near one that is not is brought
START = 256          # steps an edge is first looked at in
MOST = 4096          # vertices of an edge at most, where it follows values: the finest step is one of so many
CORNERS = 64         # so many places are followed further than that, to where an edge turns or jumps
DEEPEST = 2. ** -26  # and this share of the whole is where
INSIDE = .21, .5, .78  # where a chord is compared with the curve: at no even share, so that a ripple in step
                       # with the vertices is seen
MARGIN = .25         # units past the axes it is compared in; beyond, near a pole, it may be any distance off
MITER = 2.           # the outline's miter limit then: where so many short sides turn a corner, each would spike
TIME = 10.           # seconds of the scene that are looked at of what follows its clock
VALUES = 98, 57      # how many of the values an area follows are looked at, and then between them


def input_leaf() -> Expr:
    """What stands for the input in the formula of an edge's point."""
    return Tracker().read("value")


def spread(scaling) -> Callable:
    """`(a, b, u)`: the input a share `u` of the way from `a` to `b`, as a graph is sampled, evenly in its parameter."""
    def between(a, b, u):
        if scaling is None:
            return a + u * (b - a)
        a, b = scaling.inverse_function(a), scaling.inverse_function(b)
        return scaling.function(a + u * (b - a))

    return between


@dataclass
class Side:
    """One graph's part of an edge: its point at the input `leaf`, and the `room` (left, bottom, right,
    top) it is compared in."""

    leaf: Expr
    point: tuple
    room: tuple

    def drawn(self, xs) -> np.ndarray:
        """The points at an array of inputs, where nothing in them follows a value."""
        owner = self.leaf.owner
        got = [_value(e, {(id(owner.node), "value", owner.component): xs}) for e in self.point]
        return np.stack([np.broadcast_to(np.asarray(g, dtype=float), xs.shape) for g in got], axis=-1)

    def at(self, xs) -> list:
        return [[*X.replace_leaves(self.point, lambda e, x=x: X.lift(x) if e is self.leaf else None), 0.] for x in xs]

    def off(self, p: np.ndarray) -> np.ndarray:
        """How far the points between the first and the last of `p`, `(..., points, 2)`, are from the
        chord of these, at most. Where it has a value between them and none at one of them, that is far."""
        a, b, q = p[..., :1, :], p[..., -1:, :], p[..., 1:-1, :]
        with np.errstate(all="ignore"):
            far = _distance(q, a, b - a)
            ends = np.isfinite(a).all(axis=-1) & np.isfinite(b).all(axis=-1)
        return np.where(self.inside(q), np.where(ends, np.nan_to_num(far), math.inf), 0.).max(axis=-1)

    def inside(self, q: np.ndarray) -> np.ndarray:
        return np.all((q >= self.room[:2]) & (q <= self.room[2:]), axis=-1)


@dataclass
class Edges:
    """The edges of an area that follows values, from `a` to `b` along one graph and back along another
    or the axis: `whole` makes its vertices of theirs."""

    a: object
    b: object
    sides: list
    whole: Callable
    count: int
    scaling: object = None

    def __post_init__(self):
        self._spread = spread(self.scaling)

    def settled(self, compiler) -> list | None:
        """The vertices it needs over the values the timeline takes it to; None where those it has do."""
        exprs = [e for s in self.sides for e in s.point] + [self.a, self.b]
        values = _Values(compiler, exprs, {id(s.leaf.owner.node) for s in self.sides})
        if not self._leaves(values, VALUES[0]):
            return None
        a, b = (values.of(e, VALUES[0]) for e in (self.a, self.b))
        rising, falling = np.all(a <= b), np.all(a >= b)
        if rising or falling:  # fixed inputs, which stay where the curve turns
            low, high = (a, b) if rising else (b, a)
            ends = float(low.min()), float(high.max())
            def inputs(u, n):
                lo, hi = (values.of(e, n) for e in ((self.a, self.b) if rising else (self.b, self.a)))
                return np.clip(self._spread(*ends, u)[None, :], lo, hi)
        else:
            def inputs(u, n):
                return self._spread(values.of(self.a, n), values.of(self.b, n), u[None, :])

        us = np.linspace(0., 1., START + 1)
        for n in VALUES if values.moves else VALUES[:1]:
            us = needed([(s, lambda u, s=s, n=n: values.points(s, inputs(u, n), n)) for s in self.sides], us, moving=values.moves)
        us = us[1:-1]
        if not (rising or falling):
            xs = [self._spread(self.a, self.b, u) for u in us]
        else:
            xs = [self._spread(*ends, u) for u in us]
            xs = [x for x in xs if np.any((x > low) & (x < high))]
            lo, hi = (self.a, self.b) if rising else (self.b, self.a)
            held = [X.maximum(x, lo) if x <= low.max() else x for x in xs]  # by an end that passes it
            xs = [X.minimum(h, hi) if x >= high.min() else h for x, h in zip(xs, held)]
            if not rising:
                xs = xs[::-1]
        return self.whole([s.at([self.a, *xs, self.b]) for s in self.sides])

    def _leaves(self, values, n: int) -> bool:
        """Whether an edge through the vertices it has leaves the curve at some value."""
        inside = np.array(INSIDE) if self.count > 160 else np.linspace(0., 1., max(5, 2 + 400 // self.count))[1:-1] * .98 + .01
        step = np.arange(self.count) / self.count
        u = (step[:, None] + np.array([0., *inside, 1.]) / self.count).ravel()
        x = self._spread(values.of(self.a, n), values.of(self.b, n), u[None, :])
        return any(s.off(values.points(s, x, n).reshape(-1, self.count, len(inside) + 2, 2)).max(initial=0.) > KEPT
                   for s in self.sides)


def needed(curves, us, *, moving: bool = False) -> np.ndarray:
    """The shares `us` and those besides that `curves` need, each a `Side` and its points `(values, shares, 2)` at
    shares, for the chords between to be as near as `FINE`."""
    least = 1. / MOST if moving else DEEPEST
    done, todo = [us], np.stack([us[:-1], us[1:]], axis=1)
    while len(todo):
        a, b = todo.T
        u = a[:, None] + (b - a)[:, None] * np.array([0., *INSIDE, 1.])
        off = np.max([side.off(points(u.ravel()).reshape(-1, len(todo), len(INSIDE) + 2, 2)).max(axis=0)
                      for side, points in curves], axis=0)
        far = off > FINE
        wide = b - a > least * 1.01
        todo = todo[far & (wide | (np.count_nonzero(far & ~wide) <= CORNERS) & (b - a > DEEPEST))]
        if not len(todo) or sum(map(len, done)) > 4 * MOST:
            break
        middle = todo.mean(axis=1)
        done.append(middle)
        todo = np.concatenate([np.stack([todo[:, 0], middle], axis=1), np.stack([middle, todo[:, 1]], axis=1)])
    return np.unique(np.concatenate(done))


def _distance(q, a, way) -> np.ndarray:
    """From points to the stretches that start at `a` and go `way`."""
    size = np.sum(way * way, axis=-1)
    t = np.clip(np.sum((q - a) * way, axis=-1) / np.where(size > 0, size, 1.), 0., 1.)
    return np.hypot(*np.moveaxis(q - a - t[..., None] * way, -1, 0))


def refined(side: Side, a: float, b: float, between, drawn) -> list | None:
    """The points between the ends of an edge that stands still, where the polygon `drawn` leaves the
    curve; else None."""
    us = needed([(side, lambda u: side.drawn(between(a, b, u))[None])], np.linspace(0., 1., START + 1))
    curve = side.drawn(between(a, b, us))
    drawn = np.array([p[:2] for p in drawn], dtype=float)
    if _apart(side, curve, drawn) <= KEPT and _apart(side, drawn, curve) <= KEPT:
        return None
    return [np.array([*p, 0.]) for p in curve[1:-1] if np.isfinite(p).all()]


def _apart(side, points, line) -> float:
    """How far the furthest of `points` in the room is from a polyline."""
    points, line = points[side.inside(points)], line[np.isfinite(line).all(axis=1)]
    if not len(points) or len(line) < 2:
        return 0.
    way = np.diff(line, axis=0)
    parts = np.array_split(points, 1 + len(points) * len(way) // 500_000)
    return max(float(_distance(p[:, None], line[:-1], way).min(axis=1).max()) for p in parts)


def check_fill(curve, compiler) -> None:
    """Refuses a filled curve whose formula jumps where the curve does not (`where`, `mod`, `floor`, or
    `clip`, which is two of the first): the engine breaks it there, and each piece is filled between its
    own ends."""
    node = curve.node
    shown = node.base("fill_opacity")
    if not node.clips("fill_opacity") and not isinstance(shown, Expr) and not shown > 0:
        return
    jumps = _jumps(node.components[:2])
    if not jumps:
        return
    from palladion.layout.ink import Unread

    try:
        values = _Values(compiler, list(node.components[:2]), ())
    except (Unread, NotImplementedError):
        return
    n, (a, b) = VALUES[1] if values.moves else 1, node.t_range
    t = np.linspace(a, b, MOST + 1)

    def over(exprs, at) -> np.ndarray:
        held = {**values.held(n), "along": at}
        return np.stack([np.broadcast_to(np.asarray(_value(e, held), dtype=float), (n, len(at))) for e in exprs], axis=-1)

    cells = over(jumps, t)
    for row in range(n):
        at = np.flatnonzero(np.any(cells[row, 1:] != cells[row, :-1], axis=-1))
        if not 0 < len(at) <= 200:
            continue
        low, high, was = t[at], t[at + 1], cells[row, at]
        for _ in range(40):  # to where it jumps
            middle = (low + high) / 2
            same = np.all(over(jumps, middle)[row] == was, axis=-1)
            low, high = np.where(same, middle, low), np.where(same, high, middle)
        ends = over(node.components[:2], np.array([a, b]))[row]
        before, after = over(node.components[:2], low)[row], over(node.components[:2], high)[row]
        meets = np.hypot(*(after - before).T) < .01
        corners = np.concatenate([ends[:1], before, ends[1:]])
        if not (meets.all() and np.isfinite(corners).all()):
            continue  # pieces apart from each other
        x, y = corners.T
        if .5 * abs(np.sum(x * np.roll(y, -1) - np.roll(x, -1) * y)) > .02:  # what the pieces leave out or take in
            made = getattr(node, "site", None)
            raise ValueError(
                f"{type(curve).__name__}{f' (made at {made[0]}:{made[1]})' if made else ''}: its formula jumps at "
                f"t = {round(float(low[0]), 6) + 0.:g} (where, mod, floor, clip), though the curve goes on there, so it is "
                "drawn in pieces and each is filled between its own ends. Fill under a plotted curve with ax.get_area(graph); or write the formula "
                "without the jump, with abs, expr.minimum(a, b) and expr.maximum(a, b)")


def _jumps(formula) -> list:
    """What changes at once in a formula as its parameter goes on: the whole part of a `mod`, a `floor`, the
    condition of a `where`."""
    found, seen, stack = [], set(), list(formula)
    while stack:
        e = stack.pop()
        if id(e) in seen or not e.has_param or e.has_loop:
            continue
        seen.add(id(e))
        if e.op in (Op.Floor, Op.Ceil):
            found.append(e)
        elif e.op == Op.Mod:
            found.append(X.floor(e.args[0] / e.args[1]))
        elif e.op == Op.Select:
            found.append(X.where(e.args[0], 1., 0.))
        stack.extend(e.args)
    return found


class _Values:
    """The values an area follows, over what the timeline takes them to: each between its ends, all the
    others anywhere between theirs."""

    def __init__(self, compiler, exprs, own):
        from palladion.layout.ink import Reads, Unread, _base, _source

        self.spans: list = []
        reads, seen, stack = Reads(compiler), set(own), [e for e in exprs if isinstance(e, Expr)]
        while stack:
            for leaf in X.leaves(stack.pop()):
                if leaf.op == Op.Time and "time" not in seen:
                    seen.add("time")
                    self.spans.append(("time", (0., TIME)))
                if leaf.op != Op.Read:
                    continue
                node, prop, k = key = _source(leaf.owner)
                if id(node) in own or (id(node), prop, k) in seen:
                    continue
                seen.add((id(node), prop, k))
                base = _base(*key)
                if node.clips(prop):
                    try:
                        self.spans.append(((id(node), prop, k), reads.span(key)))
                    except Unread:  # moved by what gives no ends to it: where it starts
                        pass
                elif isinstance(base, Expr):
                    stack.append(base)
        self.spans = [s for s in self.spans if s[1][1] > s[1][0]]
        self.moves = bool(self.spans)
        self._held: dict = {}

    def held(self, n: int) -> dict:
        if n not in self._held:
            steps = np.linspace(0., 1., n if self.moves else 1)
            out = self._held[n] = {}
            for i, (key, (low, high)) in enumerate(self.spans):
                # One goes through its values in order, and each other in an order of its own: a lattice of
                # good points (Kronecker), with all at their least and all at their most among them.
                at = steps if i == 0 else np.where((steps == 0) | (steps == 1), steps, (steps * n * math.sqrt(_PRIMES[i % 8])) % 1.)
                out[key] = (low + at * (high - low))[:, None]
        return self._held[n]

    def of(self, e, n: int) -> np.ndarray:
        """An expression at each of `n` values, `(values, 1)`."""
        got = _value(e, self.held(n))
        return np.broadcast_to(np.asarray(got, dtype=float), (n if self.moves else 1, 1))

    def points(self, side, xs, n: int) -> np.ndarray:
        """The curve at the inputs `xs`, `(values, inputs)`."""
        owner = side.leaf.owner
        held = {**self.held(n), (id(owner.node), "value", owner.component): xs}
        got = [np.asarray(_value(e, held), dtype=float) for e in side.point]
        shape = np.broadcast_shapes((n if self.moves else 1, 1), np.shape(xs), *(g.shape for g in got))
        return np.stack([np.broadcast_to(g, shape) for g in got], axis=-1)


_PRIMES = 2, 3, 5, 7, 11, 13, 17, 19


def _value(e, held: dict):
    """An expression, its reads as `held` has them and its parameter `along`."""
    from palladion.layout.ink import _Over

    class Over(_Over):
        def value(self, e, frame):
            return held.get("time", 0.) if e.op == Op.Time else super().value(e, frame)

    if not isinstance(e, Expr):
        return float(e)
    with np.errstate(all="ignore"):
        return Over([held.get("along")], held).value(e, None)
