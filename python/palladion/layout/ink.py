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
from palladion.core import ExprPath, SampledCurve
from palladion.core import ParametricCurve as CoreCurve
from palladion.core.nodes import FromCurrent
from palladion.expr import Expr
from palladion.ir.schema_fb import ExprOp as Op
from palladion.mobject.frame import frame_of
from palladion.mobject.membership import to_scene
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.mobject.typeset import Typeset

from .beside import SPACING, Mark, evenly, length, lies_on

SAMPLES = 1200, 400         # points a formula is read at along a curve, and along one that follows values
STEPS = 98, 12, 6           # values tried of each one an object follows, where it follows 1, 2 or 3: a prime
                            # number of steps, so that what goes to and fro is not met at one phase each time
NEAR = .02    # units: what moves is read at values so many that it goes no further than this from one to the next,
MOST = 4000, 2_000_000  # but at no more values, and points in all, than these
_FLAT = np.linspace(0., 1., 9)[:, None]
_NONE = None, None, None


class Later(Exception):
    """What is asked follows a value, and the timeline that moves it is not written yet."""


class Unread(Exception):
    """What an object draws cannot be told from the values it follows; says why."""


# -- the values ------------------------------------------------------------------------------

class Reads:
    """The values the scene's expressions read, `known` once a compile has written the timeline's clips.
    With `state`, the script's (`ScriptState`), each is the number the plays so far left it at, and
    `at_line` holds the properties of nodes that were read so."""

    def __init__(self, compiler=None, state=None):
        self.known, self._state, self._now, self._rests = compiler is not None, state, {}, {}
        self.at_line: dict[tuple, tuple] = {}
        self._compiler, self._spans = compiler, {}
        self._items = {} if compiler is None else {
            id(iv): item for item in compiler.items if (iv := compiler.intervals.get(id(item))) is not None}

    def rows(self, key, make) -> tuple[list, object]:
        """What `make(reads)` measures of `key`, a part: arrays with a row for each set of the values it
        follows, and what else it says. A kind of `Reads` that is asked at many sets keeps them."""
        return make(self)

    def once(self, key, make):
        """What `make()` gives, which a kind of `Reads` may keep."""
        return make()

    def mark(self, key, name: str, parts, room) -> Mark:
        """`mark_of`, which a kind of `Reads` may keep."""
        return mark_of(name, parts, self, room)

    def at_start(self, node, prop, now, clip, frame):
        """Gives the expressions of `clip` of `node.prop`, which starts at `frame`, where the property is `now`, with
        what they read as it starts for numbers; as they are, for a kind of `Reads` that does not know it."""
        return lambda exprs: exprs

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
                if self._state is not None:
                    self._hold(leaf)
                    continue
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

    def _hold(self, leaf) -> None:
        """Takes the number a value has at the script's line."""
        from palladion.mobject.values import fold

        v = fold(self._state.resolve_controls((leaf,))[0])
        if isinstance(v, Expr):
            raise Unread("a value it follows has no number that is known at this line")
        node, prop, k = _source(leaf.owner)
        self._now[id(node), prop, k] = v
        stack = [(node, prop)]
        while stack:  # it changes with the values it is worked out from
            node, prop = key = stack.pop()
            if (id(node), prop) not in self.at_line:
                self.at_line[id(node), prop] = key
                base = node.base(prop)
                stack += [_source(e.owner)[:2] for v in (base if isinstance(base, tuple) else (base,)) if isinstance(v, Expr)
                          for e in X.leaves(v) if e.op == Op.Read]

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

    def rest(self, node, prop):
        """The value a property comes to rest at, after every clip of it; what it is given where it has
        none, an expression of other values perhaps."""
        if not node.clips(prop):
            return node.base(prop)
        n = getattr(type(node), prop).components
        self.span((node, prop, 0))
        ends = self._rests[id(node), prop]
        if any(high - low > 1e-9 * max(1., abs(low)) for low, high in ends):
            raise Unread("a value it follows does not come to rest at one number")
        return ends[0][0] if n == 1 else tuple(low for low, _ in ends)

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
        self._rests[id(node), prop] = rest
        return now

    def swept(self, exprs, along=None, room=(-math.inf, -math.inf, math.inf, math.inf)) -> tuple[np.ndarray, float]:
        """Points, `exprs` their coordinates in turn, over the values they follow, `(values, points, 2)`,
        and how far what they draw in `room` can be from all of these at a value between two."""
        free = self.followed(exprs)
        if not free:
            return self.over(exprs, along)[0].reshape(1, -1, 2), 0.
        counts = [STEPS[len(free) - 1]] * len(free)
        low, high = np.array(room[:2]) - 1., np.array(room[2:]) + 1.
        for last in (False, False, True):
            got = self.over(exprs, along, counts=counts).reshape(math.prod(counts), -1, 2)
            gaps = _gaps(np.clip(got, low, high).reshape(*counts, -1, 2), low, high, along is not None)
            wanted = [(n - 1) * max(1., gap * len(free) / NEAR) for n, gap in zip(counts, gaps)]
            most = max(math.prod(counts), min(MOST[0], MOST[1] // got.shape[1]))
            while math.prod(n + 6 for n in wanted) > most and any(w > n - 1 for w, n in zip(wanted, counts)):
                wanted = [max(n - 1., .9 * w) for w, n in zip(wanted, counts)]
            finer = [n if w <= n - 1 else _steps(w) + 1 for w, n in zip(wanted, counts)]
            if last or finer == counts:
                return got, sum(gaps) / 2
            counts = finer

    def over(self, exprs, along=None, starts=(), held=None, counts=None) -> np.ndarray:
        """`exprs` (numbers or expressions) over the values they follow, `(values, *along, exprs)`:
        `along` is what the formula's own parameter is, `starts` its others and `held` what it
        reads of the property it moves. `counts` is how many of each value."""
        held = held or {}
        free = [k for k in self.followed(exprs) if (id(k[0]), k[1], k[2]) not in held]
        if len(free) > len(STEPS):
            raise Unread(f"it follows {len(free)} values at once")
        grid = {}
        if free:
            axes = [np.linspace(*self.span(k), n) for k, n in zip(free, counts or [STEPS[len(free) - 1]] * len(free))]
            points = np.array(np.meshgrid(*axes, indexing="ij")).reshape(len(free), -1)
            grid = {(id(k[0]), k[1], k[2]): v for k, v in zip(free, points)}
        n = len(next(iter(grid.values()))) if grid else 1
        lead = 1 if along is None else np.ndim(along)
        shaped = {k: v.reshape(-1, *[1] * lead) for k, v in grid.items()}
        ev = _Over([along, *starts], {**self._now, **shaped, **held})
        with np.errstate(all="ignore"):
            out = [np.asarray(ev.value(e, None) if isinstance(e, Expr) else float(e), dtype=float) for e in exprs]
        shape = np.broadcast_shapes((n, *[1] * lead), *(() if along is None else (np.shape(along),)), *(v.shape for v in out))
        return np.stack([np.broadcast_to(v, shape) for v in out], axis=-1)


def _steps(least: float) -> int:
    """So many steps or a few more, not in time with what repeats by twos, threes or fives."""
    n = math.ceil(least)
    while math.gcd(n, 30) > 1:
        n += 1
    return n


def _gaps(points, low, high, line: bool) -> list[float]:
    """How far `points`, `(a, b, .., points, 2)`, go from one value of each to the next, at most. A
    point in the middle of a `line` counts by how far it leaves the line, not along it."""
    out = []
    for axis in range(points.ndim - 2):
        a, b = np.moveaxis(points, axis, 0)[:-1], np.moveaxis(points, axis, 0)[1:]
        by = b - a
        far = np.hypot(by[..., 0], by[..., 1])
        if line and points.shape[-2] > 2:
            for at in (a, b):
                way = np.zeros_like(at)
                way[..., 1:-1, :] = at[..., 2:, :] - at[..., :-2, :]
                size = np.hypot(way[..., 0], way[..., 1])
                off = np.abs(by[..., 0] * way[..., 1] - by[..., 1] * way[..., 0]) / np.where(size > 0, size, 1.)
                far = np.minimum(far, np.where(size > 0, off, np.inf))
        across = np.any(((a == low) & (b == high)) | ((a == high) & (b == low)), axis=-1)  # as at a pole
        far = far[np.isfinite(far) & ~across]
        out.append(float(far.max()) if far.size else 0.)
    return out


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
        rule = partial(_sampled, e) if e.op == Op.Sampled else partial(_of_a_field, e) if e.op == Op.Field else _RULES.get(e.op)
        if rule is None:
            return super().value(e, frame)
        memo = frame[2] if e.has_loop else self.memo
        if (v := memo.get(id(e))) is None:
            v = memo[id(e)] = rule(*(self.value(a, frame) for a in e.args))
        return v


def _sampled(e, x):
    t = e.owner
    return np.interp(x, np.linspace(t.domain_min, t.domain_max, len(t.values)), t.values[:, e.index])


def _of_a_field(e, *place):
    return e.owner.table.values(e.owner.column, place[:-1], place[-1])[..., e.owner.component]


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

def is_box(part) -> bool:
    """Whether what a part draws is kept clear of as one box: a text, an equation, a `Readout`."""
    return isinstance(part, Typeset) or getattr(part, "KEEPS_ROOM", False)


def pieces(mob) -> list:
    """The parts of `mob` that draw, each `is_box` whole."""
    if is_box(mob):
        return [mob]
    return ([mob] if mob._reads_own(False) else []) + [p for m in mob.submobjects for p in pieces(m)]


def _placed(part) -> tuple[list[list], bool]:
    """A part's own points where they stand in the scene, the coordinates of each group of them in
    turn, and whether each is an outline of corners: else it is a path's control points, four to
    a cubic."""
    from palladion.plot.regions import MovingRegion

    corners = isinstance(part, MovingRegion)
    try:
        groups = (to_scene(part, frame_of(part).map_groups([(part._vertices, _NONE)])) if corners else
                  part._placed_groups(False))
        groups = [(np.asarray(points), moved) for points, moved in groups]
    except (NotImplementedError, TypeError, ValueError) as e:
        raise Unread(f"it cannot be read as numbers ({e})") from None
    if not corners and isinstance(part.node, ExprPath) and not any(
            isinstance(v, Expr) for points, _ in groups for v in points.flat) and any(
            leaf.op in (Op.Read, Op.Time) for v in part.node.points for leaf in X.leaves(v)):
        raise Unread("its outline follows a value")
    return [[p + (0. if m is None else m) for row in points for p, m in zip(row[:2], moved)]
            for points, moved in groups if len(points)], corners


def _swept(part, reads: Reads, room=None) -> tuple[np.ndarray, bool, float]:
    """A part's points, `(values, points, 2)`, whether they are the corners of an outline, and how
    far it can be from them at another value (`room` given)."""
    def make(reads):
        groups, corners = _placed(part)
        if not groups:
            return [np.zeros((1, 0, 2))], (corners, 0.)
        out, slack = zip(*[reads.swept(g, room=room) if room is not None else
                           (reads.over(g).reshape(-1, len(g) // 2, 2), 0.) for g in groups])
        n = max(map(len, out))
        return [np.concatenate([a if len(a) == n else np.concatenate([a, np.repeat(a[-1:], n - len(a), axis=0)])
                                for a in out], axis=1)], (corners, max(slack))

    (points,), more = reads.rows(part, make)
    return points, *more


def _runs(points: np.ndarray, corners: bool) -> list[np.ndarray]:
    """What one value of `_swept` draws, as polylines."""
    if not corners:
        return _joined(points)
    points = points[np.isfinite(points).all(axis=1)]
    return [np.concatenate([points, points[:1]])] if len(points) else []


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


def _traced(curve, reads: Reads, room=None):
    """A curve given by a formula: each of its pieces at points along it, `(values, along, 2)`, as
    it stands in the scene, with how far it can be from them at another value (`room` given)."""
    pieces, slack = reads.rows(curve, lambda reads: tuple(map(list, zip(*_pieces_of(curve, reads, room)))))
    return zip(pieces, slack)


def _pieces_of(curve, reads: Reads, room):
    node = curve.node
    row = np.array([[*node.components[:2], 0.]], dtype=object)
    try:
        (points, moved), = to_scene(curve, frame_of(curve).map_groups([(row, _NONE)]))
    except (NotImplementedError, TypeError, ValueError) as e:
        raise Unread(f"it cannot be read as numbers ({e})") from None
    at = [p + (0. if m is None else m) for p, m in zip(points[0, :2], moved)]
    a, b = node.t_range
    edges = [a, *node.cuts, b] if a <= b else [a, *node.cuts[::-1], b]
    for start, end in zip(edges[::2], edges[1::2]):
        t = np.linspace(start, end, SAMPLES[bool(reads.followed(at))])
        yield reads.swept(at, t, room) if room is not None else (reads.over(at, t), 0.)


def _formula(curve, reads: Reads) -> list[list[np.ndarray]]:
    """A curve given by a formula, `[its unbroken parts for each value it follows]`."""
    out = None
    for placed, _ in _traced(curve, reads):
        out = [[] for _ in range(len(placed))] if out is None else out
        for parts, run in zip(out, placed):
            parts += _parted(run)
    return out


def _parted(run: np.ndarray) -> list[np.ndarray]:
    """A sampled curve cut where it is not a finite number."""
    lost = np.flatnonzero(~np.isfinite(run).all(axis=1))
    return [p for k, p in enumerate(np.split(run, lost)) for p in [p if not k else p[1:]] if len(p)]


def _across(a, b, room) -> np.ndarray:
    """Whether each step from `a` to `b` crosses the whole room, as at a pole."""
    low, high = np.array(room[:2]) - 1., np.array(room[2:]) + 1.
    return np.any(((a < low) & (b > high)) | ((a > high) & (b < low)), axis=1)


def _unjoined(run: np.ndarray, room) -> list[np.ndarray]:
    """A sampled curve cut where one step crosses the whole room, as at a pole."""
    return np.split(run, np.flatnonzero(_across(run[:-1], run[1:], room)) + 1)


def _some(shapes: np.ndarray) -> np.ndarray:
    return shapes[np.unique(np.linspace(0, len(shapes) - 1, 9).round().astype(int))]


def line_of(mob, reads: Reads, room) -> tuple[list[np.ndarray], bool]:
    """A curve in its unbroken parts at its longest, `evenly`, and whether that holds all it ever
    draws: true of a curve that a value draws, not of one that a value bends."""
    from palladion.plot.functions import ParametricFunction

    shapes: list = []
    parts = pieces(mob)
    open_ = [p for p in parts if not is_box(p) and not _filled(p)]
    for part in open_ or parts:
        if isinstance(part, ParametricFunction) and isinstance(part.node, CoreCurve):
            got = [[q for run in runs for q in _unjoined(run, room)] for runs in _formula(part, reads)]
        elif isinstance(part, ParametricFunction) and isinstance(part.node, SampledCurve):
            got = [[r for sub in part._drawn_path().get_subpaths() for r in _joined(np.asarray(sub, dtype=float)[:, :2])]]
        else:
            points, corners, _ = _swept(part, reads)
            got = [_runs(p, corners) for p in points]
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
    if is_box(part) or not hasattr(part, "get_stroke_width"):
        return 0.
    widest = float(reads.over([part.get_stroke_width()]).max()) * STROKE_WIDTH_UNIT
    if reads.known and part.node is not None and hasattr(type(part.node), "stroke_width") and part.node.clips("stroke_width"):
        try:
            widest = max(widest, reads.span((part.node, "stroke_width", 0))[1])
        except Unread:  # no ends can be given to it: as wide as it starts
            pass
    return widest / 2.


def _filled(part, reads: Reads | None = None) -> bool:
    """Whether a part is filled, as it is made or, by `reads`, at any time."""
    if not hasattr(part, "get_fill_opacity"):
        return False
    opacity = part.get_fill_opacity()
    if isinstance(opacity, Expr):
        return reads is None or float(reads.over([opacity]).max()) > 0
    return opacity > 0 or (reads is not None and reads.known and part.node is not None
                           and "fill_opacity" in part.node.property_names().values()
                           and bool(part.node.clips("fill_opacity")))


def _cloud(a, b, room) -> np.ndarray:
    """The segments from `a` to `b` as points, inside `room` and a unit around it: what a great many
    outlines come to, for what keeps clear of them all. One point is kept for each small square,
    and one in nine where the squares all around are met too: nothing outside is nearest to those."""
    low, high = np.array(room[:2]) - 1., np.array(room[2:]) + 1.
    whole = np.isfinite(a).all(axis=1) & np.isfinite(b).all(axis=1)
    a, d = a[whole], (b - a)[whole]
    with np.errstate(all="ignore"):  # Liang-Barsky, as `evenly`
        first, last = (low - a) / d, (high - a) / d
    enter = np.where(d == 0, np.where((a < low) | (a > high), np.inf, -np.inf), np.minimum(first, last)).max(axis=1)
    leave = np.where(d == 0, np.inf, np.maximum(first, last)).min(axis=1)
    enter, leave = np.clip(enter, 0., None), np.clip(leave, None, 1.)
    met = enter <= leave
    a, d, enter, leave = a[met], d[met], enter[met], leave[met]
    n = np.maximum(1, np.ceil(np.hypot(*d.T) * (leave - enter) / SPACING)).astype(int) + 1
    k = np.repeat(np.arange(len(a)), n)
    step = np.arange(len(k)) - np.repeat(np.cumsum(n) - n, n)
    points = a[k] + d[k] * (enter[k] + (leave - enter)[k] * step / (n[k] - 1))[:, None]
    i, j = np.floor((points - low) / NEAR).astype(int).T + 1
    row = int(math.ceil((high[1] - low[1]) / NEAR)) + 3
    met, last = np.unique((i * row + j)[::-1], return_index=True)  # by square, not a grid of them: a room can be vast
    inner = np.all([np.isin(met + x * row + y, met, assume_unique=True) for x in (-1, 0, 1) for y in (-1, 0, 1)], axis=0)
    inner &= (met // row % 3 != 0) | (met % row % 3 != 0)
    return points[len(points) - 1 - last[~inner]]


def _flat(points: np.ndarray, corners: bool) -> tuple[np.ndarray, np.ndarray]:
    """The segments drawn by every value of `_swept`."""
    if corners:
        lines = [run for p in points for run in _runs(p, True)]
        return np.concatenate([r[:-1] for r in lines] or [np.zeros((0, 2))]), np.concatenate(
            [r[1:] for r in lines] or [np.zeros((0, 2))])
    n = points.shape[1] // 4
    if not n:
        return points.reshape(-1, 2), points.reshape(-1, 2)
    a, b, c, d = points[:, :4 * n].reshape(-1, n, 4, 2).transpose(2, 0, 1, 3)[:, :, :, None]
    t = _FLAT
    at = (1 - t) ** 3 * a + 3 * t * (1 - t) ** 2 * b + 3 * t * t * (1 - t) * c + t ** 3 * d
    return at[:, :, :-1].reshape(-1, 2), at[:, :, 1:].reshape(-1, 2)


def mark_of(name: str, parts, reads: Reads, room) -> Mark:
    """Everything `parts` (`pieces`) draw, over every value they follow."""
    from palladion.plot.functions import ParametricFunction
    from palladion.tex.numbers import DecimalNumber

    from .columns import _growth

    points, fills, boxes, reach = [], [], [], 0.
    for part in parts:
        if is_box(part):
            at, _, slack = _swept(part, reads, room)
            at = at.reshape(-1, 2)
            if len(at):
                more = [0., 0.]
                if isinstance(part, DecimalNumber) and part.value_tracker is not None and part.value_range is not None:
                    more = [_growth(part, k) for k in (0, 1)]
                boxes.append([*(at.min(axis=0) - more - slack), *(at.max(axis=0) + more + slack)])
            continue
        wide, slack = _reach(part, reads), 0.
        if isinstance(part, ParametricFunction) and isinstance(part.node, CoreCurve):
            for shapes, off in _traced(part, reads, room):
                slack = max(slack, off)
                if len(shapes) == 1:
                    points += [e for run in _parted(shapes[0]) for q in _unjoined(run, room) for e in evenly(q, room)]
                else:
                    a, b = shapes[:, :-1].reshape(-1, 2), shapes[:, 1:].reshape(-1, 2)
                    points.append(_cloud(*(v[~_across(a, b, room)] for v in (a, b)), room))
                if _filled(part, reads):
                    fills += [run for shape in _some(shapes) for run in _parted(shape)]
        else:
            shapes, corners, slack = _swept(part, reads, room)
            if len(shapes) == 1:
                points += [e for run in _runs(shapes[0], corners) for e in evenly(run, room)]
            else:
                points.append(_cloud(*_flat(shapes, corners), room))
            if _filled(part, reads):
                # Its edge is kept clear of on its way, so a place is inside it at each value or at none.
                fills += [run for shape in _some(shapes) for run in _runs(shape, corners)]
        reach = max(reach, wide + slack)
    return Mark(name, np.concatenate(points) if points else np.zeros((0, 2)), reach, fills,
                np.array(boxes, dtype=float).reshape(-1, 4))


__all__ = ["Later", "Reads", "Unread", "line_of", "mark_of", "pieces", "reach_of"]
