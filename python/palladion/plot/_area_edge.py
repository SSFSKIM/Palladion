"""Where the edge of an area needs its vertices so that it is the curve that is drawn.

`get_area` takes its vertices where Manim samples the plot, ten to a tick. That is close to most
curves; one that ripples finely, or has a corner, leaves the edge between two of them. Here the edge
is compared with the curve, `KEPT` units being close enough to keep the vertices as they are, and is
else taken at inputs so chosen that no chord between two is further than `FINE` from the curve.
A plot that is filled itself is drawn by the engine, exactly, but in pieces where its formula jumps, each
filled on its own: `check_fill` refuses one whose pieces join to another shape than these, and one of steps, whose pieces are lines
with nothing in them.

A curve or bounds that follow values are compared once the timeline is written, over all the values
the clips take them to (`MovingRegion._settle_form`), and take one set of inputs for all of these: an
input is a number, or where the bounds pass over each other a share of the way between them. A value
that a function moves at every frame is played for them (`_Frames`). Where nobody can tell the values
before the engine draws (a bound that is where another object stands, a spring), a bound is taken to be
anywhere along the plot, and a curve gets as many vertices as an edge can have.

An edge that runs out of vertices before it is near its curve, where that can be seen, says so (`Loose`)."""

from __future__ import annotations

import math
from contextlib import suppress
from dataclasses import dataclass, replace
from itertools import product
from typing import Callable

import numpy as np

from palladion import expr as X
from palladion.core import Tracker
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import Expr
from palladion.ir.diagnostics import DiagnosticError, warn_at
from palladion.ir.schema_fb import ExprOp as Op
from palladion.layout.ink import Reads, Unread, _base, _Over, _source
from palladion.timeline.moments import _Moments, _When
from palladion.timeline.solve import NoSolverAnswered, why_missing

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
TIME = 10.           # seconds that are looked at first of what follows the scene's clock; the rest of it comes after
VALUES = 98, 57      # how many of the values an area follows are looked at, and then between them
REST = 0             # and then where some have moved and others have not, as they rest between two plays


class LooseEdgeWarning(UserWarning):
    """PLOT_APPROXIMATE (a registered warning code, cpp/ir/diagnostics/) of an area's edge."""

    def __init__(self, message: str):
        self.code, self.text = "PLOT_APPROXIMATE", message
        super().__init__(message)

    def __str__(self) -> str:
        return f"{self.code}: {self.text}"


class Loose:
    """The chords of an edge that are not near its curve and get no further vertices: how far off the
    furthest is, between which shares of the edge they lie, and how much of it they are."""

    def __init__(self):
        self.off, self.wide, self.low, self.high = 0., 0., 1., 0.

    def add(self, off, chords, points) -> None:
        """`off`, one a chord; `points`: what they were looked at in, `(values, chords, points, 2)` a side."""
        seen = np.isfinite(off) & (off > KEPT)
        if not seen.any():
            return
        self.off = max(self.off, float(off[seen].max()))
        self.low, self.high = min(self.low, float(chords[seen, 0].min())), max(self.high, float(chords[seen, 1].max()))
        for p in points:  # the shorter way: of a ripple along a plot, across it and not up and down
            with np.errstate(all="ignore"):
                way = np.nansum(np.abs(np.diff(p[:, seen], axis=2)), axis=(1, 2))
            self.wide = max(self.wide, float(way.min(axis=-1).max()))

    def tell(self, site, between=None) -> None:
        """Warns at `site` where an eye can see it. `between`: the input at a share of the edge."""
        if self.wide <= KEPT or site is None:
            return
        where = "" if between is None else f" from x = {float(between(self.low)):.6g} to {float(between(self.high)):.6g}"
        warn_at(LooseEdgeWarning(
            f"the edge of this area is up to {self.off * 135:.0f} px from the curve it follows{where}, in a picture of 1080 lines: "
            "the curve turns more often there than an edge has vertices. End x_range= before it, or fill what can be seen "
            "of it (the ripple's envelope, between two curves)"), *site)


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
    top) it is compared in. `placed`: the node of a graph that is followed wherever it is drawn
    (`ax.live`); the edge is compared where the graph was plotted."""

    leaf: Expr
    point: tuple
    room: tuple
    placed: object = None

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
    or the axis: `whole` makes its vertices of theirs. `plotted`: the ends of the graph."""

    a: object
    b: object
    sides: list
    whole: Callable
    count: int
    scaling: object = None
    plotted: tuple = (0., 1.)
    site: tuple | None = None  # the author's line, for what is said of it

    def __post_init__(self):
        self._spread = spread(self.scaling)

    def settled(self, compiler) -> list | None:
        """The vertices it needs over the values the timeline takes it to; None where those it has do."""
        try:
            read = self
            if X.moments_made:  # what is looked at has each value a moment ago written out
                told = _frames(compiler).settled
                read = replace(self, a=told(self.a), b=told(self.b), sides=[replace(s, point=told(s.point)) for s in self.sides])
            return self._settled(compiler, read)
        except (NotImplementedError, Unread):  # nobody can read the curve before the engine does
            return None if self.count >= MOST else self._through(
                [self._spread(self.a, self.b, i / MOST) for i in range(1, MOST)])

    def _settled(self, compiler, read: Edges) -> list | None:
        own = {id(s.leaf.owner.node) for s in self.sides}, {id(s.placed) for s in self.sides if s.placed is not None}
        curve, ends = [e for s in read.sides for e in s.point], (read.a, read.b)
        try:
            values = _Values(compiler, [*curve, *ends], *own)
            known = not values.lost
        except Unread:
            known = False
        if not known:  # the ends then, which may be anywhere on the plot
            try:
                values = _Values(compiler, curve, *own, ends=[tuple(map(float, self.plotted))] * 2)
            except (TypeError, DiagnosticError) as e:
                raise Unread(str(e)) from None
            if values.lost:
                raise Unread("a value it follows is moved by what gives no ends to it")
            ends = "a", "b"
        looked = [VALUES[0], *([REST] if values.rests else [])]
        if not any([read._leaves(values, ends, n) for n in looked]):
            return None
        a, b = (np.concatenate([values.of(e, n) for n in looked]) for e in ends)
        rising, falling = known and np.all(a <= b), known and np.all(a >= b)
        if rising or falling:  # fixed inputs, which stay where the curve turns
            low, high = (a, b) if rising else (b, a)
            across = float(low.min()), float(high.max())
            def inputs(u, n):
                lo, hi = (values.of(e, n) for e in (ends if rising else ends[::-1]))
                return np.clip(self._spread(*across, u)[None, :], lo, hi)
        else:
            def inputs(u, n):
                return self._spread(*(values.of(e, n) for e in ends), u[None, :])

        us, loose = np.linspace(0., 1., START + 1), Loose()
        for n in (*VALUES, *looked[1:]) if values.moves else VALUES[:1]:
            us = needed([(s, lambda u, s=s, n=n: values.points(s, inputs(u, n), n)) for s in read.sides], us, loose, moving=values.moves)
        loose.tell(self.site)
        us = us[1:-1]
        if not (rising or falling):
            xs = [self._spread(self.a, self.b, u) for u in us]
        else:
            xs = [self._spread(*across, u) for u in us]
            xs = [x for x in xs if np.any((x > low) & (x < high))]
            lo, hi = (self.a, self.b) if rising else (self.b, self.a)
            held = [X.maximum(x, lo) if x <= low.max() else x for x in xs]  # by an end that passes it
            xs = [X.minimum(h, hi) if x >= high.min() else h for x, h in zip(xs, held)]
            if not rising:
                xs = xs[::-1]
        return self._through(xs)

    def _through(self, xs) -> list:
        return self.whole([s.at([self.a, *xs, self.b]) for s in self.sides])

    def _leaves(self, values, ends, n: int) -> bool:
        """Whether an edge through the vertices it has leaves the curve at some value."""
        inside = np.array(INSIDE) if self.count > 160 else np.linspace(0., 1., max(5, 2 + 400 // self.count))[1:-1] * .98 + .01
        step = np.arange(self.count) / self.count
        u = (step[:, None] + np.array([0., *inside, 1.]) / self.count).ravel()
        x = self._spread(*(values.of(e, n) for e in ends), u[None, :])
        return any(s.off(values.points(s, x, n).reshape(-1, self.count, len(inside) + 2, 2)).max(initial=0.) > KEPT
                   for s in self.sides)


def needed(curves, us, loose: Loose, *, moving: bool = False) -> np.ndarray:
    """The shares `us` and those besides that `curves` need, each a `Side` and its points `(values, shares, 2)` at
    shares, for the chords between to be as near as `FINE`; those that stay further off go to `loose`."""
    least = 1. / MOST if moving else DEEPEST
    done, todo = [us], np.stack([us[:-1], us[1:]], axis=1)
    while len(todo):
        a, b = todo.T
        u = a[:, None] + (b - a)[:, None] * np.array([0., *INSIDE, 1.])
        at = [points(u.ravel()).reshape(-1, len(todo), len(INSIDE) + 2, 2) for _, points in curves]
        off = np.max([side.off(p).max(axis=0) for (side, _), p in zip(curves, at)], axis=0)
        far = off > FINE
        wide = b - a > least * 1.01
        cut = far & (wide | (np.count_nonzero(far & ~wide) <= CORNERS) & (b - a > DEEPEST)) & (sum(map(len, done)) <= 4 * MOST)
        if (left := far & ~cut).any():
            loose.add(off[left], todo[left], [p[:, left] for p in at])
        todo = todo[cut]
        if not len(todo):
            break
        middle = todo.mean(axis=1)
        done.append(middle)
        todo = np.concatenate([np.stack([todo[:, 0], middle], axis=1), np.stack([middle, todo[:, 1]], axis=1)])
    us = np.sort(np.concatenate(done))  # np.unique, which loads numpy.ma
    return us[np.concatenate(([True], us[1:] != us[:-1]))]


def _distance(q, a, way) -> np.ndarray:
    """From points to the stretches that start at `a` and go `way`."""
    size = np.sum(way * way, axis=-1)
    t = np.clip(np.sum((q - a) * way, axis=-1) / np.where(size > 0, size, 1.), 0., 1.)
    return np.hypot(*np.moveaxis(q - a - t[..., None] * way, -1, 0))


def refined(side: Side, a: float, b: float, between, drawn) -> list | None:
    """The points between the ends of an edge that stands still, where the polygon `drawn` leaves the
    curve; else None."""
    loose = Loose()
    us = needed([(side, lambda u: side.drawn(between(a, b, u))[None])], np.linspace(0., 1., START + 1), loose)
    loose.tell(X.call_site(), lambda u: between(a, b, u))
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
    `clip`, which is two of the first), and one that goes from step to step: the engine breaks it there, and each piece is filled
    between its own ends."""
    node = curve.node
    shown = node.base("fill_opacity")
    if not node.clips("fill_opacity") and not isinstance(shown, Expr) and not shown > 0:
        return
    if not _jumps(node.components[:2]):
        return
    with suppress(NotImplementedError, Unread):  # it follows what only the engine knows
        _check_pieces(curve, tuple(node.components[:2]), compiler)


def _check_pieces(curve, formula, compiler) -> None:
    node = curve.node
    if X.moments_made:
        formula = _frames(compiler).settled(formula)
    jumps, values, steps = _jumps(formula), _Values(compiler, formula), _of_steps(formula)
    n, (a, b) = VALUES[1] if values.moves else 1, node.t_range
    t = np.linspace(a, b, MOST + 1)

    def over(exprs, at) -> np.ndarray:
        held = {**values.held(n), "along": at}
        return np.stack([np.broadcast_to(np.asarray(_value(e, held), dtype=float), (n, len(at))) for e in exprs], axis=-1)

    cells = over(jumps, t)
    for row in range(n):
        at = np.flatnonzero(np.any(cells[row, 1:] != cells[row, :-1], axis=-1))
        if not len(at) or len(at) > 200 and not steps:
            continue
        at = at[:200]
        low, high, was = t[at], t[at + 1], cells[row, at]
        for _ in range(40):  # to where it jumps
            middle = (low + high) / 2
            same = np.all(over(jumps, middle)[row] == was, axis=-1)
            low, high = np.where(same, middle, low), np.where(same, high, middle)
        ends = over(formula, np.array([a, b]))[row]
        before, after = over(formula, low)[row], over(formula, high)[row]
        meets = np.hypot(*(after - before).T) < .01
        if not meets.all() and np.isfinite(ends).all() and (steps or _hollow(over(formula, t)[row], at)):
            raise ValueError(
                f"{_who(curve)}: it goes in steps, the first at t = {round(float(low[0]), 6) + 0.:g}. A filled curve is broken "
                "there, and each piece is filled between its own ends, so nothing is under it. Fill under a plotted curve with "
                "ax.get_area(graph), whose sides stand at the steps; or take the fill away, fill_opacity=0")
        corners = np.concatenate([ends[:1], before, ends[1:]])
        if not (meets.all() and np.isfinite(corners).all()):
            continue  # pieces apart from each other
        x, y = corners.T
        if .5 * abs(np.sum(x * np.roll(y, -1) - np.roll(x, -1) * y)) > .02:  # what the pieces leave out or take in
            raise ValueError(
                f"{_who(curve)}: its formula jumps at "
                f"t = {round(float(low[0]), 6) + 0.:g} (where, mod, floor, clip), though the curve goes on there, so it is "
                "drawn in pieces and each is filled between its own ends. Fill under a plotted curve with ax.get_area(graph); or write the formula "
                "without the jump, with abs, expr.minimum(a, b) and expr.maximum(a, b)")


def _who(curve) -> str:
    made = getattr(curve.node, "site", None)
    return f"{type(curve).__name__}{f' (made at {made[0]}:{made[1]})' if made else ''}"


def _hollow(points, at) -> bool:
    """Whether no piece of a curve has anything in it to see, broken after each of the points `at`."""
    held = 0.
    for x, y in (p.T for p in np.split(points, at + 1)):
        held += .5 * abs(np.sum(x * np.roll(y, -1) - np.roll(x, -1) * y))
    return held < .02


def _of_steps(formula) -> bool:
    """Whether it reads samples of which each stands for all that is nearest to it (`smooth=False`)."""
    return any(e.op in (Op.Sampled, Op.Field) and _nearest(e) for e in _with_param(formula))


def _nearest(e) -> list:
    """The numbers whose whole parts say which sample such a reading takes; none for any other reading."""
    if e.op == Op.Sampled:
        t = e.owner
        return [] if t.between != "nearest" else [X.clip((e.args[0] - t.domain_min) / (t.domain_max - t.domain_min), 0, 1) * (len(t.values) - 1) + .5]
    axes, column = e.owner.table.axes, e.owner.table.columns[e.owner.column]
    if column.kind != "whole":
        return []
    at = [(p - a.first) / a.step for p, a in zip(e.args, axes)]  # noqa: B905  (the moment follows the places)
    return [(X.clip(q, 0, a.count - 1) if a.past == "edge" else q) + .5 for q, a in zip(at, axes, strict=True)]


def _with_param(formula):
    """What of a formula goes by its parameter, each once, outside of loops."""
    seen, stack = set(), list(formula)
    while stack:
        e = stack.pop()
        if id(e) in seen or not e.has_param or e.has_loop:
            continue
        seen.add(id(e))
        yield e
        stack.extend(e.args)


def _jumps(formula) -> list:
    """What changes at once in a formula as its parameter goes on: the whole part of a `mod`, a `floor`, the
    condition of a `where`, the sample that is the nearest."""
    found = []
    for e in _with_param(formula):
        if e.op in (Op.Floor, Op.Ceil):
            found.append(e)
        elif e.op == Op.Mod:
            found.append(X.floor(e.args[0] / e.args[1]))
        elif e.op == Op.Select:
            found.append(X.where(e.args[0], 1., 0.))
        elif e.op in (Op.Sampled, Op.Field):
            found.extend(X.floor(q) for q in _nearest(e))
    return found


class _Values:
    """The values an area follows, over what the timeline takes them to: each between its ends, all the
    others anywhere between theirs. `ends`: more of them, called "a" and "b". `lost`: whether one is
    moved so that its ends are not known; it is then as it starts."""

    def __init__(self, compiler, exprs, own=(), placed=(), ends=()):
        self.spans, self.lost, self._placed, long = [], False, placed, 0.
        reads, seen, stack = Reads(compiler), set(own), [e for e in exprs if isinstance(e, Expr)]
        while stack:
            for leaf in X.leaves(stack.pop()):
                if leaf.op == Op.Time and "time" not in seen:
                    seen.add("time")
                    long = _length(compiler)
                    self.spans.append(("time", (0., TIME)))
                if leaf.op != Op.Read or _of_placed(leaf, placed):
                    continue
                node, prop, k = key = _source(leaf.owner)
                if id(node) in own or (id(node), prop, k) in seen:
                    continue
                seen.add((id(node), prop, k))
                base = _base(*key)
                if node.clips(prop):
                    try:
                        span = _span(compiler, reads, key)
                    except Unread:
                        self.lost = True
                    else:
                        self.spans.append(((id(node), prop, k), span))
                elif isinstance(base, Expr):
                    stack.append(base)
        self.spans = [s for s in [*self.spans, *zip("ab", ends)] if s[1][1] > s[1][0]]
        self.moves = bool(self.spans)
        self.rests = len(self.spans) > 1 or long > TIME
        self._long, self._held = long, {}

    def held(self, n: int) -> dict:
        """`n` values of each, or those at `REST`: each at one of its ends, and what is left of the scene."""
        if n not in self._held:
            out, count = {}, len(self.spans)
            if n != REST:
                shares = self._lattice(n if self.moves else 1)
            else:
                shares = np.array(list(product((0., 1.), repeat=count)) if count <= 6 else
                                  [*np.eye(count), *1. - np.eye(count), *np.tri(count)])
            for i, (key, (low, high)) in enumerate(self.spans):
                at = low + shares[:, i] * (high - low)
                if n == REST and key == "time":
                    at = low + shares[:, i] * ((self._long or high) - low)
                out[key] = at[:, None]
            if n == REST and self._long > TIME:
                for (key, (low, high)), at in zip(self.spans, self._lattice(sum(VALUES)).T):
                    low, high = (TIME, self._long) if key == "time" else (low, high)
                    out[key] = np.concatenate([out[key], (low + at * (high - low))[:, None]])
            self._held[n] = out
        return self._held[n]

    def _lattice(self, n: int) -> np.ndarray:
        """`n` rows of how far each value is on its way. One goes through its values in order, and each other
        in an order of its own: a lattice of good points (Kronecker), with all at their least and all at their
        most among them."""
        steps = np.linspace(0., 1., n)
        inner = (steps != 0) & (steps != 1)
        return np.stack([steps, *(np.where(inner, (steps * n * math.sqrt(_PRIMES[i % 8])) % 1., steps)
                                  for i in range(1, len(self.spans)))], axis=-1)

    def _count(self, n: int) -> int:
        return len(next(iter(self.held(n).values()))) if self.moves else 1

    def of(self, e, n: int) -> np.ndarray:
        """An expression, or one of the `ends`, at each of `n` values, `(values, 1)`."""
        got = self.held(n)[e] if isinstance(e, str) else self._value(e, self.held(n))
        return np.broadcast_to(np.asarray(got, dtype=float), (self._count(n), 1))

    def points(self, side, xs, n: int) -> np.ndarray:
        """The curve at the inputs `xs`, `(values, inputs)`."""
        owner = side.leaf.owner
        held = {**self.held(n), (id(owner.node), "value", owner.component): xs}
        got = [np.asarray(self._value(e, held), dtype=float) for e in side.point]
        shape = np.broadcast_shapes((self._count(n), 1), np.shape(xs), *(g.shape for g in got))
        return np.stack([np.broadcast_to(g, shape) for g in got], axis=-1)

    def _value(self, e, held):
        return _value(e, held, self._placed)


def _of_placed(leaf, placed) -> bool:
    return bool(placed) and leaf.owner.channel == "world" and id(leaf.owner.node) in placed


def _length(compiler) -> float:
    """The scene's, in seconds; 0 where it has no timeline, or no engine is there to say (some tests)."""
    if compiler.root_item is None:
        return 0.
    try:
        frames = _frames(compiler)._solve().frames
    except Unread:
        return 0.
    return frames * compiler.core.frame / FLICKS_PER_SECOND


def _span(compiler, reads, key) -> tuple[float, float]:
    """The least and the most a value is taken to: between the ends of its clips in any order they may have
    or, where a clip has none, over the frames of the scene as it plays."""
    try:
        return reads.span(key)
    except Unread:
        return _frames(compiler).span(key)


def _frames(compiler) -> _Frames:
    """The one of a compile, which plays each value once."""
    got = compiler.__dict__.setdefault("_area_frames", _Frames(compiler))
    got.asking.clear()  # what a refusal left there
    return got


class _Frames(_Moments):
    """What a value is at every frame, where a function moves it at each (an updater): the function's
    steps are run from what the value is as they begin, as the build runs them (what one reads of another's
    may be a frame newer here). It asks the solver itself, and leaves what the compile has asked alone."""

    KINDS = *_Moments.KINDS, "step"

    def __init__(self, compiler):
        super().__init__(compiler)
        self.runs, self.spans, self.index = {}, {}, {}

    def span(self, key) -> tuple[float, float]:
        node, prop, k = key
        got = self.spans.get((id(node), prop, k))
        if got is None:
            now = X.param()
            try:
                formula = X.lift(self.property(node, prop, k, _When(now)))
                times = np.arange(self._solve().frames + 1) * (self.compiler.core.frame / FLICKS_PER_SECOND)
                got = _value(formula, {"along": times})
            except (NotImplementedError, RecursionError) as e:
                raise Unread(str(e)) from None
            if not np.isfinite(got).all():
                raise Unread("a value it follows is not a finite number")
            got = self.spans[id(node), prop, k] = float(np.min(got)), float(np.max(got))
        return got

    def _refuse(self, why: str):
        raise Unread(why)

    def _solve(self):
        c = self.compiler
        if self.solved is None:
            if c.root_item is None:
                self._refuse("the solver does not place what plays")
            self.solved = c._ask_solver(c.core.timing_wire)
            if self.solved is None:
                if c.for_build:
                    raise NoSolverAnswered(why_missing())
                self._refuse("no solver is there to place what plays")
            self.index = dict(zip(map(id, c.core.intervals()), self.solved.intervals))
        return self.solved

    def _frames_of(self, interval):
        self._solve()
        return self.index.get(id(interval))

    def _value(self, node, clip, k: int, when: _When):
        if clip.kind != "step":
            return super()._value(node, clip, k, when)
        return X.sampled(self._run(node, clip), when.time, k)

    def _run(self, node, clip):
        """What the steps of a clip make of the value, a sample a frame."""
        if id(clip) in self.runs:
            if self.runs[id(clip)] is None:
                self._refuse(f"{clip.prop.name} is moved by what it moves itself")
            return self.runs[id(clip)]
        self.runs[id(clip)] = None
        n, name, frame = clip.prop.components, clip.prop.name, self.compiler.core.frame
        start, end = self._span(clip)
        began = _When(start / FLICKS_PER_SECOND, start, "capture")
        state = [float(_value(self.property(node, name, i, began, clip), {})) for i in range(n)]
        now, dt, count = X.param(n + 3), frame / FLICKS_PER_SECOND, (end - start) // frame

        def itself(e):  # as the frame before left it, however the function reads it
            mine = e.op == Op.Read and not e.owner.captured and e.owner.channel == "property" and e.owner.node is node
            return X.param(1 + e.owner.component) if mine and _source(e.owner)[1] == name else None

        steps = [self.at(e, _When(now), None, clip) for e in X.replace_leaves(clip.expr, itself)]
        rows = [state]
        for j in range(1, count + 1):
            play = _Over([j / count, *rows[-1], j * dt, dt, start / FLICKS_PER_SECOND + j * dt], {})
            rows.append([float(play.value(e, None)) for e in steps])
        try:
            table = X.lookup(start / FLICKS_PER_SECOND, max(end, start + frame) / FLICKS_PER_SECOND,
                                   rows if count else rows * 2)
        except ValueError as e:
            raise Unread(str(e)) from None
        self.runs[id(clip)] = table
        return table


_PRIMES = 2, 3, 5, 7, 11, 13, 17, 19


def _value(e, held: dict, placed=()):
    """An expression, its reads as `held` has them and its parameter `along`; the place of a node of
    `placed` as where it was made."""
    class Over(_Over):
        def value(self, e, frame):
            if e.op == Op.Time:
                return held.get("time", 0.)
            if e.op in X.MOMENTS:  # in what a value it reads is made of
                raise Unread("a value it follows is one of a moment ago")
            if e.op == Op.Read and _of_placed(e, placed):
                return float(e.owner.component % 5 == 0)
            return super().value(e, frame)

    if not isinstance(e, Expr):
        return float(e)
    with np.errstate(all="ignore"):
        return Over([held.get("along")], held).value(e, None)
