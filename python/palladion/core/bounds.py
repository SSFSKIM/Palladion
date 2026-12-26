"""The least and the most a property can be over one frame, for `core/reach.py` to leave out what
cannot show: a group that is on by a clock (`g.visible = clock.read("value", 1) > .5`), a drop that
has faded (`where(t < at, 0, ...)`).

Bounds, since a frame may be sampled at several instants between it and the next. They hold for any
rounding: where a value varies they are a little wide, and a comparison is decided only where they
are clearly apart. What this file does not know (a read of a place, a spring, most functions) is
anything at all, and keeps its node."""

from __future__ import annotations

import math
import operator

from palladion.expr import Expr, Op

from . import nodes as N
from .timing import FLICKS_PER_SECOND

ANY = (-math.inf, math.inf)
OFF, ON, EITHER = (0., 0.), (1., 1.), (0., 1.)
_DEEP = 60  # an expression deeper than this, with the properties it reads, is anything
_READ = (N.Tracker.value.pid, N.Node.visible.pid, N.Node.opacity.pid)  # which nothing but its clips changes
_ARITHMETIC = {Op.Add: operator.add, Op.Sub: operator.sub, Op.Mul: operator.mul, Op.Div: operator.truediv}


def _wide(lo: float, hi: float) -> tuple:
    return lo - 1e-9 * max(1., abs(lo)), hi + 1e-9 * max(1., abs(hi))


def _less(a: tuple, b: tuple) -> tuple:
    """`a < b`; the same of `a <= b`, but where both are one number."""
    slack = 1e-9 * max(1., *(abs(x) for x in (*a, *b)))
    return ON if a[1] < b[0] - slack else OFF if a[0] > b[1] + slack else EITHER


class Bounds:
    """At frame `at`; `track(node)` gives a node's clips by property id, each `(start, end, clip)` in
    frames, `end(clip)` a clip as what it holds once it has ended, and `own(node)` whether it has time of its own,
    of which nothing is known here."""

    def __init__(self, at: int, frame: int, track, end, own=lambda node: False):
        self.at, self.track, self.end, self.own = at, track, end, own
        self.second = frame / FLICKS_PER_SECOND  # of a frame
        self.now = _wide(at * self.second, (at + 1) * self.second)
        self._known: dict[tuple, tuple] = {}

    def zero(self, n: N.Node, prop: N.Prop) -> bool:
        """Whether `prop`, of one component, is 0 all through the frame."""
        return self._property(n, prop.pid, 0)[0] == OFF

    def of_time(self, e: Expr, now: tuple) -> tuple:
        """The bounds of `e`, an expression of time alone, over the seconds `now`."""
        return self._of(e, _wide(*now), ANY, {}, 0)

    def _property(self, n: N.Node, pid: int, depth: int) -> tuple:
        """The bounds of each component of a property of `n`."""
        key = id(n), pid
        if key not in self._known:
            count = len(N.UNSET[pid])
            self._known[key] = (ANY,) * count  # met again on the way: a cycle, which the build refuses
            v, now, local, *about = self._source(n, pid)
            if not v or isinstance(v, N.FromCurrent):
                v = (None,) * count
            memo: dict[int, tuple] = {}
            got = [ANY if x is None else self._of(x, now, local, memo, depth) for x in v]
            self._known[key] = tuple(_wide(*x) if about and x != OFF else x for x in got)
        return self._known[key]

    def _source(self, n: N.Node, pid: int) -> tuple:
        """What gives the property's value: (its components, the time it is taken at, the clip's own
        where its expressions have one, and with a fourth, only about it). No components: not known."""
        unknown = (), ANY, ANY
        live = [x for x in self.track(n).get(pid, ()) if x[0] <= self.at and not (x[2].release and x[1] <= self.at)]
        if any([c.additive for *_, c in live]):
            return unknown
        running = [x for x in live if x[1] > self.at]
        if running:  # one: the build refuses two
            start, _, c = running[0]
            if c.kind == "tween" and isinstance(c.start, tuple) and {type(x) for x in (*c.start, *c.end)} == {float} \
                    and c.start == c.end:
                return c.end, self.now, ANY
            if c.kind != "expr":
                return unknown
            return c.expr, self.now, _wide((self.at - start) * self.second, (self.at + 1 - start) * self.second)
        if not live:
            return n._props.get(pid, N.UNSET[pid]), self.now, ANY
        start, end, c = max(live, key=lambda x: (x[1], x[0]))
        held = self.end(c)
        if held.rate is not None or c.kind in ("spring", "warp"):
            return unknown
        if c.kind == "tween":
            return held.end, _wide(end * self.second, end * self.second), ANY, True  # from + (to - from): 0 if that is `to`
        if c.kind != "expr":  # a number, or a function of the clip's progress and of what it began with
            return held.expr, ANY, ANY
        return c.expr, _wide(end * self.second, end * self.second), _wide(*[(end - start) * self.second] * 2)

    def _of(self, e, now: tuple, local: tuple, memo: dict, depth: int) -> tuple:
        if not isinstance(e, Expr):
            return float(e), float(e)
        got = memo.get(id(e))
        if got is None:
            got = ANY if depth > _DEEP else self._node(e, now, local, memo, depth + 1)
            if math.isnan(got[0]) or math.isnan(got[1]):
                got = ANY
            memo[id(e)] = got
        return got

    def _node(self, e: Expr, now: tuple, local: tuple, memo: dict, depth: int) -> tuple:
        op = e.op
        if op == Op.Const:
            return e.value, e.value
        if op == Op.Time:
            return now
        if op == Op.Param:
            return local if e.index == 0 else ANY
        if op == Op.Read:
            r = e.owner
            if r.channel != "property" or r.property not in _READ or r.captured or now is not self.now or self.own(r.node):
                return ANY
            return self._property(r.node, r.property, depth)[r.component]
        if op not in _KNOWN:
            return ANY
        if op in (Op.Div, Op.Mod) and e.args[1].op != Op.Const:
            return ANY
        a, *rest = (self._of(x, now, local, memo, depth) for x in e.args)
        if op == Op.Select:
            yes, no = rest
            return no if a == OFF else yes if a[0] > 0 else (min(yes[0], no[0]), max(yes[1], no[1]))
        if op == Op.Neg:
            return -a[1], -a[0]
        if op == Op.Abs:
            return (0. if a[0] <= 0 <= a[1] else min(abs(a[0]), abs(a[1]))), max(abs(a[0]), abs(a[1]))
        if op == Op.Not:
            return ON if a == OFF else OFF if a[0] > 0 else EITHER
        if op == Op.Floor:
            return ANY if math.isinf(a[0]) or math.isinf(a[1]) else (float(math.floor(a[0])), float(math.floor(a[1])))
        b, = rest
        if op == Op.Mod:
            by = b[0]
            if not 0 < by < math.inf or math.isinf(a[0]) or math.isinf(a[1]):
                return ANY
            rounds = math.floor(a[0] / by)
            if rounds != math.floor(a[1] / by):  # it begins again somewhere in between
                return 0., by
            return max(_wide(a[0] - rounds * by, 0.)[0], 0.), min(_wide(0., a[1] - rounds * by)[1], by)
        if op in _ARITHMETIC:
            if math.isinf(a[0] + a[1] + b[0] + b[1]) or math.isnan(a[0] + a[1] + b[0] + b[1]):
                return ANY
            if op == Op.Mul and OFF in (a, b):
                return OFF
            f = _ARITHMETIC[op]
            if op == Op.Div and b[0] == 0:
                return ANY
            if a[0] == a[1] and b[0] == b[1]:
                return f(a[0], b[0]), f(a[0], b[0])
            ends = [f(x, y) for x in a for y in b]
            return _wide(min(ends), max(ends))
        if op == Op.Min:
            return min(a[0], b[0]), min(a[1], b[1])
        if op == Op.Max:
            return max(a[0], b[0]), max(a[1], b[1])
        if op == Op.And:
            return OFF if OFF in (a, b) else ON if a[0] > 0 and b[0] > 0 else EITHER
        if op == Op.Or:
            return ON if a[0] > 0 or b[0] > 0 else OFF if a == b == OFF else EITHER
        if a[0] == a[1] and b[0] == b[1]:  # two numbers, compared as the engine compares them
            x, y = a[0], b[0]
            return ON if (x < y if op == Op.Lt else x <= y if op == Op.Le else x == y) else OFF
        less = _less(a, b)
        if op == Op.Eq:
            return OFF if less == ON or _less(b, a) == ON else EITHER
        return less


_KNOWN = frozenset((Op.Select, Op.Floor, Op.Mod, Op.Neg, Op.Abs, Op.Not, Op.Min, Op.Max, Op.And, Op.Or, Op.Lt, Op.Le, Op.Eq,
                    *_ARITHMETIC))
