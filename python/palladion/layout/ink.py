"""What an object draws, as numbers a layout can measure against: `beside.Curve` and `beside.Mark`.

An object's points may follow values (`ValueTracker`s). What it draws then is everything it draws
over the values they are ever given: the value each starts at and those the timeline's clips take
it to. This asks no clip when it plays, so it holds for any order of them, and it may be more than
one frame shows, never less, but for a value taken past its ends while it moves (a rate function
that overshoots is included). `Reads` keeps those values; before the timeline is written there are
none, and an object that reads one is `Later`.
"""

from __future__ import annotations

import math
from functools import partial

import numpy as np

from palladion import expr as X
from palladion.core import ParametricCurve as CoreCurve
from palladion.core import SampledCurve
from palladion.core.nodes import FromCurrent
from palladion.expr import Expr
from palladion.ir.schema_fb import ExprOp as Op
from palladion.mobject.frame import frame_of
from palladion.mobject.membership import to_scene
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.mobject.typeset import Typeset

from .beside import Mark, evenly, length, lies_on

SAMPLES = 1200, 400         # points a formula is read at along a curve, and along one that follows values
STEPS = 98, 12, 6           # values tried of each one an object follows, where it follows 1, 2 or 3: a prime
                            # number of steps, so that what goes to and fro is not met at one phase each time
_FLAT = np.linspace(0., 1., 9)[:, None]


class Later(Exception):
    """What is asked follows a value, and the timeline that moves it is not written yet."""


class Unread(Exception):
    """What an object draws cannot be told from the values it follows; says why."""


# -- the values ------------------------------------------------------------------------------

class Reads:
    """The values the scene's expressions read, `known` once a compile has written the timeline's clips."""

    def __init__(self, compiler=None):
        self.known = compiler is not None
        self._compiler, self._spans = compiler, {}
        self._items = {} if compiler is None else {
            id(iv): item for item in compiler.items if (iv := compiler.intervals.get(id(item))) is not None}

    def _in_turn(self, a, b) -> bool:
        """Whether clip `a` is known to be over when `b` starts."""
        a, b = self._items.get(id(a.interval)), self._items.get(id(b.interval))
        return a is not None and b is not None and self._compiler._before(a, b)

    def followed(self, exprs) -> list:
        """The `(node, property, component)` that change, of those `exprs` read in the end."""
        found, seen, stack = {}, set(), [e for e in exprs if isinstance(e, Expr)]
        while stack:
            for leaf in X.leaves(stack.pop()):
                if id(leaf) in seen or leaf.op not in (Op.Read, Op.Time):
                    continue
                seen.add(id(leaf))
                if not self.known:
                    raise Later
                if leaf.op == Op.Time:
                    raise Unread("it follows the time")
                node, prop, k = key = _source(leaf.owner)
                if node.clips(prop):
                    found.setdefault((id(node), prop, k), key)
                elif isinstance(v := _base(*key), Expr):
                    stack.append(v)
        return list(found.values())

    def span(self, key) -> tuple[float, float]:
        """The least and greatest value one of them takes."""
        node, prop, k = key
        name = id(node), prop
        if name not in self._spans:
            n = getattr(type(node), prop).components
            self._spans[name] = None  # being found: a value that follows itself has no span
            self._spans[name] = self._swept(node, prop, n)
        spans = self._spans[name]
        if spans is None:
            raise Unread("a value it follows is worked out from itself")
        return spans[k]

    def _swept(self, node, prop, n) -> list[tuple[float, float]]:
        """All it takes, `now`. `rest` is what it can be as a clip starts: what the clip before
        left it at, where they are known to come in turn, not what it passed on the way."""
        now = [_hull(self.over([_base(node, prop, k)])) for k in range(n)]
        rest, before = now, None
        for clip in node.clips(prop):
            if before is not None and not self._in_turn(before, clip):
                rest = now
            before, now = clip, list(now)
            if clip.additive or clip.kind not in ("tween", "progress"):
                raise Unread(f"a value it follows is moved by a {clip.kind if not clip.additive else 'sum'}, which "
                             "gives no ends to it")
            if clip.kind == "tween":
                rate = np.array([0., 1.]) if clip.rate is None else self.over([clip.rate], np.linspace(0., 1., 65))
                least, most = min(0., float(rate.min())), max(1., float(rate.max()))
                first = rest if isinstance(clip.start, FromCurrent) else [self.over([clip.start[k]]) for k in range(n)]
                rest = [_hull(self.over([clip.end[k]])) for k in range(n)]
                for k in range(n):
                    reach = _hull(np.append(first[k], rest[k]))
                    more = max(most - 1., -least) * (reach[1] - reach[0])
                    now[k] = min(now[k][0], reach[0] - more), max(now[k][1], reach[1] + more)
                if clip.rate is not None and abs(float(self.over([clip.rate], np.array([1.])).ravel()[0]) - 1.) > 1e-9:
                    rest = now  # it does not end at its end (`there_and_back`)
            else:  # by its progress and what each component is as it starts, at the ends of what that can be
                starts = np.array(np.meshgrid(*rest)).reshape(n, -1)[:, :, None]
                p = np.linspace(0., 1., 65)[None, :]
                held = {(id(node), prop, k): starts[k] for k in range(n)}
                got = [self.over([e], p, starts, held) for e in clip.expr[:n]]
                now = [_hull(np.append(v, now[k])) for k, v in enumerate(got)]
                rest = [_hull(v[:, -1]) for v in got]
        return now

    def over(self, exprs, along=None, starts=(), held=None) -> np.ndarray:
        """`exprs` (numbers or expressions) over the values they follow, `(values, *along, exprs)`:
        `along` is what the formula's own parameter is, `starts` its others and `held` what it
        reads of the property it moves."""
        held = held or {}
        free = [k for k in self.followed(exprs) if (id(k[0]), k[1], k[2]) not in held]
        if len(free) > len(STEPS):
            raise Unread(f"it follows {len(free)} values at once")
        grid = {}
        if free:
            axes = [np.linspace(*self.span(k), STEPS[len(free) - 1]) for k in free]
            points = np.array(np.meshgrid(*axes, indexing="ij")).reshape(len(free), -1)
            grid = {(id(k[0]), k[1], k[2]): v for k, v in zip(free, points)}
        n = len(next(iter(grid.values()))) if grid else 1
        lead = 1 if along is None else np.ndim(along)
        shaped = {k: v.reshape(-1, *[1] * lead) for k, v in grid.items()}
        ev = _Over([along, *starts], {**shaped, **held})
        with np.errstate(all="ignore"):
            out = [np.asarray(ev.value(e, None) if isinstance(e, Expr) else float(e), dtype=float) for e in exprs]
        shape = np.broadcast_shapes((n, *[1] * lead), *(() if along is None else (np.shape(along),)), *(v.shape for v in out))
        return np.stack([np.broadcast_to(v, shape) for v in out], axis=-1)


class _Over(X._Eval):
    """An expression over arrays: its parameters `params` and its reads as `reads` has them."""

    def __init__(self, params, reads):
        super().__init__()
        self.params, self.reads = params, reads

    def value(self, e, frame):
        if e.op == Op.Param:
            return self.params[e.index]
        if e.op == Op.Read:
            node, prop, k = key = _source(e.owner)
            got = self.reads.get((id(node), prop, k))
            if got is None:
                v = _base(*key)
                got = self.value(v, None) if isinstance(v, Expr) else v
            return got
        rule = _RULES.get(e.op) if e.op != Op.Sampled else partial(_sampled, e)
        if rule is None:
            return super().value(e, frame)
        memo = frame[2] if e.has_loop else self.memo
        if (v := memo.get(id(e))) is None:
            v = memo[id(e)] = rule(*(self.value(a, frame) for a in e.args))
        return v


def _sampled(e, x):
    t = e.owner
    return np.interp(x, np.linspace(t.domain_min, t.domain_max, len(t.values)), t.values[:, e.index])


_RULES = {
    Op.Select: lambda c, a, b: np.where(np.asarray(c) != 0, a, b),
    Op.Not: lambda a: (np.asarray(a) == 0) * 1.,
    Op.And: lambda a, b: ((np.asarray(a) != 0) & (np.asarray(b) != 0)) * 1.,
    Op.Or: lambda a, b: ((np.asarray(a) != 0) | (np.asarray(b) != 0)) * 1.,
    Op.Min: np.minimum, Op.Max: np.maximum, Op.Mod: lambda a, b: np.mod(a, b),
    Op.Pow: lambda a, b: np.power(np.asarray(a, dtype=float), b), Op.Sin: np.sin, Op.Cos: np.cos, Op.Tan: np.tan,
    Op.Asin: np.arcsin, Op.Acos: np.arccos, Op.Atan: np.arctan, Op.Atan2: np.arctan2, Op.Sinh: np.sinh,
    Op.Cosh: np.cosh, Op.Tanh: np.tanh, Op.Exp: np.exp, Op.Log: np.log,
}


def _source(target) -> tuple:
    if target.channel != "property":
        raise Unread("it follows where another object is drawn")
    node = target.node
    return node, node.property_names()[target.property], target.component


def _base(node, prop, k):
    v = node.base(prop)
    if isinstance(v, FromCurrent):
        raise Unread("a value it follows has no start")
    return v if getattr(type(node), prop).components == 1 else v[k]


def _hull(values) -> tuple[float, float]:
    values = np.asarray(values, dtype=float)
    if not np.isfinite(values).all():
        raise Unread("a value it follows is not a finite number")
    return float(values.min()), float(values.max())


# -- the points ------------------------------------------------------------------------------

def pieces(mob) -> list:
    """The parts of `mob` that draw, each text or equation whole."""
    if isinstance(mob, Typeset):
        return [mob]
    return ([mob] if mob._reads_own(False) else []) + [p for m in mob.submobjects for p in pieces(m)]


def _drawn(part, reads: Reads) -> np.ndarray:
    """A part's own points where they stand in the scene, `(values, points, 2)`: a path's control
    points, four to a cubic."""
    out = []
    for points, moved in part._placed_groups(False):
        flat = list(points[:, :2].reshape(-1)) + [0. if v is None else v for v in moved[:2]]
        if any(isinstance(v, Expr) for v in flat):
            got = reads.over(flat)[:, 0]
            out.append(got[:, :-2].reshape(len(got), -1, 2) + got[:, None, -2:])
        else:
            out.append((np.array(flat[:-2], dtype=float).reshape(-1, 2) + flat[-2:])[None])
    if not out:
        return np.zeros((1, 0, 2))
    n = max(len(a) for a in out)
    return np.concatenate([a if len(a) == n else np.repeat(a[-1:], n, axis=0) for a in out], axis=1)


def _joined(points: np.ndarray) -> list[np.ndarray]:
    """A path's cubics as polylines, one for each part drawn without lifting the pen."""
    n = len(points) // 4
    if not n:
        return [points] if len(points) else []
    a, b, c, d = points[:4 * n].reshape(n, 4, 2).transpose(1, 0, 2)
    t = _FLAT[None]
    curves = (1 - t) ** 3 * a[:, None] + 3 * t * (1 - t) ** 2 * b[:, None] + 3 * t * t * (1 - t) * c[:, None] + t ** 3 * d[:, None]
    lifts = np.flatnonzero(np.abs(d[:-1] - a[1:]).max(axis=1) > 1e-6) + 1
    return [run.reshape(-1, 2) for run in np.split(curves, lifts)]


def _formula(curve, reads: Reads) -> list[list[np.ndarray]]:
    """A curve given by a formula, `[its unbroken parts for each value it follows]`."""
    node, out = curve.node, None
    a, b = node.t_range
    edges = [a, *node.cuts, b] if a <= b else [a, *node.cuts[::-1], b]
    for start, end in zip(edges[::2], edges[1::2]):
        t = np.linspace(start, end, SAMPLES[bool(reads.followed(node.components[:2]))])
        got = reads.over(list(node.components[:2]), t)  # (values, along, 2)
        (_, moved), = where = to_scene(curve, frame_of(curve).map_groups([(np.zeros((1, 3)), (None,) * 3)]))
        turn = np.array([to_scene(curve, frame_of(curve).map_groups([(np.eye(3)[k:k + 1], (None,) * 3)]))[0][0][0, :2]
                         - where[0][0][0, :2] for k in (0, 1)])
        off = reads.over([where[0][0][0, i] + (0. if moved[i] is None else moved[i]) for i in (0, 1)])[:, 0]
        n = max(len(got), len(off))
        placed = np.broadcast_to(got, (n, *got.shape[1:])) @ turn + np.broadcast_to(off, (n, 2))[:, None]
        out = [[] for _ in range(n)] if out is None else out
        for parts, run in zip(out, placed):
            lost = np.flatnonzero(~np.isfinite(run).all(axis=1))
            parts += [p for k, p in enumerate(np.split(run, lost)) for p in [p if not k else p[1:]] if len(p)]
    return out


def _unjoined(run: np.ndarray, room) -> list[np.ndarray]:
    """A sampled curve cut where one step crosses the whole room, as at a pole."""
    low, high = np.array(room[:2]) - 1., np.array(room[2:]) + 1.
    a, b = run[:-1], run[1:]
    over = np.any(((a < low) & (b > high)) | ((a > high) & (b < low)), axis=1)
    return np.split(run, np.flatnonzero(over) + 1)


def line_of(mob, reads: Reads, room) -> tuple[list[np.ndarray], bool]:
    """A curve in its unbroken parts at its longest, `evenly`, and whether that holds all it ever
    draws: true of a curve that a value draws, not of one that a value bends."""
    from palladion.plot.functions import ParametricFunction

    shapes: list = []
    parts = pieces(mob)
    open_ = [p for p in parts if not isinstance(p, Typeset) and not _filled(p)]
    for part in open_ or parts:
        if isinstance(part, ParametricFunction) and isinstance(part.node, CoreCurve):
            got = [[q for run in runs for q in _unjoined(run, room)] for runs in _formula(part, reads)]
        elif isinstance(part, ParametricFunction) and isinstance(part.node, SampledCurve):
            got = [[r for sub in part._drawn_path().get_subpaths() for r in _joined(np.asarray(sub, dtype=float)[:, :2])]]
        else:
            got = [_joined(p) for p in _drawn(part, reads)]
        shapes.append(got)
    n = max((len(s) for s in shapes), default=1)
    drawn = [[e for s in shapes for run in s[min(v, len(s) - 1)] for e in evenly(run, room)] for v in range(n)]
    longest = max(range(n), key=lambda v: length(drawn[v]))
    whole = drawn[longest]
    return whole, all(lies_on(runs, whole, slack=.04) for v, runs in enumerate(drawn) if v != longest)


def reach_of(mob, reads: Reads) -> float:
    """Half the width of the widest stroke `mob` is ever drawn with, in units."""
    return max((_reach(p, reads) for p in pieces(mob)), default=0.)


def _reach(part, reads: Reads) -> float:
    if isinstance(part, Typeset) or not hasattr(part, "get_stroke_width"):
        return 0.
    widest = float(reads.over([part.get_stroke_width()]).max()) * STROKE_WIDTH_UNIT
    if reads.known and part.node is not None and hasattr(type(part.node), "stroke_width") and part.node.clips("stroke_width"):
        try:
            widest = max(widest, reads.span((part.node, "stroke_width", 0))[1])
        except Unread:  # no ends can be given to it: as wide as it starts
            pass
    return widest / 2.


def _filled(part) -> bool:
    return hasattr(part, "get_fill_opacity") and part.get_fill_opacity() > 0


def mark_of(name: str, parts, reads: Reads, room) -> Mark:
    """Everything `parts` (`pieces`) draw, over every value they follow."""
    from palladion.plot.functions import ParametricFunction
    from palladion.tex.numbers import DecimalNumber

    from .columns import _growth

    points, fills, boxes, reach = [], [], [], 0.
    for part in parts:
        if isinstance(part, Typeset):
            at = _drawn(part, reads).reshape(-1, 2)
            if len(at):
                more = [0., 0.]
                if isinstance(part, DecimalNumber) and part.value_tracker is not None and part.value_range is not None:
                    more = [_growth(part, k) for k in (0, 1)]
                boxes.append([*(at.min(axis=0) - more), *(at.max(axis=0) + more)])
            continue
        reach = max(reach, _reach(part, reads))
        if isinstance(part, ParametricFunction) and isinstance(part.node, CoreCurve):
            runs = [q for shape in _formula(part, reads) for run in shape for q in _unjoined(run, room)]
        else:
            shapes = _drawn(part, reads)
            runs = [run for shape in shapes for run in _joined(shape)]
            if _filled(part):
                fills += runs
        points += [e for run in runs for e in evenly(run, room)]
    return Mark(name, np.concatenate(points) if points else np.zeros((0, 2)), reach, fills,
                np.array(boxes, dtype=float).reshape(-1, 4))


__all__ = ["Later", "Reads", "Unread", "line_of", "mark_of", "pieces", "reach_of"]
