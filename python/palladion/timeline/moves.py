"""Moves of one object that overlap in time, made one.

A clip starts from the value it finds and holds the end it reaches, so the engine takes one clip of a property at a
time. Where moves of one node overlap, what they say together is worked out here and written as one clip of each
property.

They are taken in the order they start. Of two that start together the move of a part comes before that of the whole,
which carries its parts, and else the one written first. Each is a map of the placement that those before it give at
the same moment, so two shifts add up, and a turn goes on while its object walks. Three things follow.

- What a move read of its own object where it started (the middle it turns about, how large it is) goes on with what the
  earlier moves of that whole object do (`Together._carried`). What the parts do by themselves meanwhile does not shift
  the middle of the whole.
- A move to a place ends there, whatever the earlier ones did. The box it is placed by is the one its object has at that
  end.
- An earlier move that is still running then goes on from there by what it has left (`Together._applied`).

What an object did as it was leaving goes back where it comes in again before it is gone (`takeover.Returns`), and the
entrance's own way in is left out.

Other clips are left as they are written.
"""

from __future__ import annotations

import math
from collections import namedtuple
from dataclasses import replace
from types import SimpleNamespace

import numpy as np

from palladion import expr as X
from palladion.core.nodes import Glyph, Group, Node, Tracker, _Container
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import _alike, _is, add, affine_vector, edit_live, inverse, less, matmul3, matrix, mul
from palladion.mobject.values import fold
from palladion.rate import smooth

from .mapped import _CLOCK, _PLACE, _apart, _components, _is_place, _numbers, _Some, _travels, ends_as_it_starts
from .presence import _read_targets, _subtree

_LINEAR = _PLACE[1:]
_NEAR = 1e-12  # of a move's length: a clock made of another's ends no later than its own would
_ORIGIN = (0., 0., 0.)
_ONE = X.const(1.)

When = namedtuple("When", "at frame")  # the frame `frame`, or (not `at`) any moment, with every clock held from there on
NOW, END = When(False, math.inf), When(True, math.inf)
_Carried = namedtuple("_Carried", "linear away")  # how what a move read has been mapped, and how far its middle went


class OverlapRefused(DiagnosticError, NotImplementedError):
    """What moves of one object that overlap cannot do together, at the author's line."""


class Edit:
    """What one animation does to where its nodes stand: `values[id(node), property]` is `fn(p, *current)` of its clip's
    progress. The clip runs from frame `first` to `last`; `window` is the part of it that is this animation's own
    (another member of its group may start later or end earlier)."""

    def __init__(self, item, interval, first, last, *, by=(), index=0, window=(0., 1.)):
        self.item, self.interval, self.by, self.index = item, interval, by or (item,), index
        self.first, self.last, self.window = first, last, window
        self.begins, self.ends = (first + w * (last - first) for w in window)
        self.nodes, self.values, self.adds = {}, {}, set()
        self.stops = {}  # id(node) -> the writer whose moves of it stand still from this one's start
        self.step = 0  # of an instant: how many of its frame's the script plays before it, one after another
        self.back, self.until = {}, {}  # id(node) -> of one that was leaving: the entrance over which what it did goes
        # back; the frame on which a later leaving takes the node off, where all of it does at once
        self.left_out = set()  # (id(node), property) of an entrance's own way in, where its object is still there
        self._own, self._templates, self._kinds = None, {}, {}

    def takes(self, node, prop, fn, adds=False) -> None:
        self.nodes[id(node)] = node
        self.values[id(node), prop] = fn
        if adds:
            self.adds.add((id(node), prop))

    @property
    def own(self) -> set:
        """The ids of the nodes it moves, by themselves or with what holds them."""
        if self._own is None:
            self._own = {id(m) for n in self.nodes.values() for m in _subtree(n)}
        return self._own

    def template(self, node, prop, progress=None) -> tuple:
        """The edit of `prop`, of its progress (parameter 0, or a number) and the property's components (from 1)."""
        key = id(node), prop, progress
        if key not in self._templates:
            n = getattr(type(node), prop).components
            out = self.values[id(node), prop](X.param() if progress is None else progress, *(
                X.param(i + 1) for i in range(n)))
            self._templates[key] = tuple(map(X.lift, _components(out)))
        return self._templates[key]

    def _maps(self, node) -> list:
        """The templates of its maps of `node`, by property."""
        return [(p, self.template(node, p)) for p in _PLACE if (id(node), p) in self.values.keys() - self.adds]

    # -- what kind of edit it is, asked of its values
    def reads(self, node) -> list:
        """What it read, where it started, of the nodes it moves."""
        return [r for _, out in self._maps(node) for r in _read_targets(out) if r.captured and id(r.node) in self.own]

    def placed(self, node, prop) -> np.ndarray:
        """Which components of `prop` end at a value of their own, whatever they were."""
        key = "placed", id(node), prop
        if key not in self._kinds:
            out = dict(self._maps(node)).get(prop)
            n = getattr(type(node), prop).components
            still = np.full(n, out is not None and prop != "rotation")
            if still.any():
                away = [X.param(n + 1 + i) for i in range(3)]
                if prop == "translation":
                    out = X.replace_leaves(out, _travels(node, self.own, away))
                for seed in range(3):
                    still &= ~_apart(*(_numbers(out, self._elsewhere(prop, n, _Some(seed), k)) for k in (0., 1.)))
            self._kinds[key] = still
        return self._kinds[key]

    def _elsewhere(self, prop, n, some, k):
        """Numbers for a template at its end, with its object found elsewhere (`k`), or larger."""
        def leaf(e):
            if e.op == X.Op.Param and (e.index == 0 or e.index > n):
                return k * some(("away", e.index - n)) if e.index else 1.
            v = some.leaf(e)
            if prop != "scale":
                return v + k * some(("away", e.index)) if e.op == X.Op.Param else v
            own = e.op == X.Op.Param or id(e.owner.node) in self.own and e.owner.channel != "property"
            return v * (1 + k) if own else v

        return leaf

    def by_its_box(self, node) -> bool:
        """Whether how large its object is, and not only where its middle is, says what it does to `node`."""
        key = "box", id(node)
        if key not in self._kinds:
            self._kinds[key] = self.placed(node, "translation").any() or any(
                any(map(self._own_box, _read_targets(out))) and (
                    prop != "translation" or any(_apart(*(_numbers(out, self._larger(p, _Some(seed), k)) for k in (
                        0., 1.))).any() for seed, p in enumerate((*_CLOCK, 1.)))) for prop, out in self._maps(node))
        return self._kinds[key]

    def _own_box(self, r) -> bool:
        return r.channel not in ("property", "world") and r.captured and id(r.node) in self.own

    def _larger(self, p, some, k):
        def leaf(e):
            if e.op == X.Op.Param and e.index == 0:
                return p
            if e.op == X.Op.Read and self._own_box(e.owner):
                return some.leaf(e) + k * some(("size", e.owner.component % 3)) * (1 if e.owner.component > 2 else -1)
            return some.leaf(e)

        return leaf


    @property
    def instant(self) -> bool:
        return self.first == self.last

    def jumps(self, node) -> bool:
        """Whether it puts `node` somewhere else as it starts, wherever that is, as a fade that comes in from a side
        does."""
        key = "jumps", id(node)
        if key not in self._kinds:
            self._kinds[key] = not self.reads(node) and not all(ends_as_it_starts(SimpleNamespace(
                node=node, prop=p, finish=None, value=lambda _, cur, p=p: self.values[id(node), p](0., *cur)))
                for p in _PLACE if (id(node), p) in self.values)
        return self._kinds[key]


def in_order(edits) -> list:
    """The edits as they are taken: by where they begin, and of those that begin together an instant first, a part's
    before that of what holds it, else as written."""
    def begins(e):
        return e.begins, not e.instant, e.step

    left, out = sorted(edits, key=lambda e: (*begins(e), e.index)), []
    while left:
        with_first = [e for e in left if begins(e) == begins(left[0])]
        first = next(e for e in with_first if not any(x.nodes.keys() < e.nodes.keys() for x in with_first))
        left.remove(first)
        out.append(first)
    return out


class Together:
    """What the edits of one node make of it. `clock` is the frames over which progress (parameter 0) runs, or None where
    only an instant is asked for. `found` says what is found: `start(node, property)` as the first of them starts, and
    as an edit does `capture(edit, leaf)`, what a leaf of its template is there, `place(edit, node)`, where the node is
    in what holds it, and `box(edit, read, linear)`, the box a read tells of with `linear` made on its node, about where
    the node is; and `done(instant)`, whether one amid the others has been. Everything is a number where these are."""

    def __init__(self, node, edits, found, clock=None):
        self.node, self.edits, self.clock = node, tuple(in_order(edits)), clock
        self.capture, self.box, self.place, self.done = found.capture, found.box, found.place, vars(found).get("done")
        self.found = {p: tuple(found.start(node, p)) for p in _PLACE}
        self.known = {}
        self.stops = {id(e): e.back[id(node)].begins for e in edits if id(node) in e.back}
        # ^ id(edit) -> the frame from which it stands still here

    # -- the clocks
    def _progress(self, e, when):
        limit = min(when.frame, self.stops.get(id(e), math.inf))
        share = float(limit >= e.first) if e.instant else min(max((limit - e.first) / (e.last - e.first), 0.), 1.)
        if when.at or e.instant and self.clock != (e.first, e.last):
            now = share
        else:
            first, last = self.clock
            if (e.first, e.last) == (first, last):
                now = X.param()
            else:
                now = X.clip((X.param() * ((last - first) * (1 + _NEAR)) + (first - e.first)) / (e.last - e.first), 0., 1.)
            now = now if share == 1. else X.minimum(now, share)
        if (back := e.back.get(id(self.node))) is not None:
            along = self._progress(back, when)
            lo, hi = back.window
            return fold(now * (1. - smooth(along if (lo, hi) == (0., 1.) else X.clip((along - lo) / max(hi - lo, 1e-9), 0., 1.))))
        if (until := e.until.get(id(self.node))) is not None:
            if when.at:
                return 0. if when.frame >= until else now
            first, last = self.clock
            return X.where(X.param() * ((last - first) * (1 + _NEAR)) >= until - first, 0., now)
        return now

    def _started(self, e):
        if e.instant:
            return self.done(e)
        first, last = self.clock
        return X.param() * ((last - first) * (1 + _NEAR)) >= e.first - first

    # -- where the node is
    def pose(self, edits=None, when=NOW) -> dict:
        """What `edits` (all of them by default), one on another, make of the node, by property."""
        edits = self.edits if edits is None else edits
        key = tuple(map(id, edits)), when
        if key not in self.known:
            out = self.found
            if edits:
                before, e = edits[:-1], edits[-1]
                out = self.pose(before, when)
                if not when.at or e.first < when.frame or e.first == when.frame and (e.instant or e.jumps(self.node)):
                    out = self._applied(e, before, out, when)
            self.known[key] = out
        return self.known[key]

    def _applied(self, e, before, cur, when) -> dict:
        out = dict(cur)
        for prop in _PLACE:
            if (id(self.node), prop) not in e.values:
                continue
            new = self._value(e, prop, before, cur, when)
            placed = e.placed(self.node, prop)
            if placed.any() and any(min(j.ends, self.stops.get(id(j), math.inf)) > e.ends for j in before):
                # what an earlier move has left to do after this one's end comes on top of where this one ends
                then = When(when.at, min(when.frame, e.ends))
                held = self.pose(before, then)
                there = self._value(e, prop, before, held, then)
                new = [v if not still else mul(a, fold(x / h)) if prop == "scale" else add(a, less(x, h))
                       for v, still, a, x, h in zip(new, placed, there, cur[prop], held[prop], strict=True)]
            if not when.at and e.first > self.clock[0]:
                new = [v if v is x else X.where(self._started(e), v, x) for v, x in zip(new, cur[prop], strict=True)]
            out[prop] = tuple(new)
        return out

    def _value(self, e, prop, before, cur, when) -> list:
        """The edit `e` of `prop` where the node is `cur`, as `before` have left it."""
        progress = self._progress(e, when)
        maps = (id(self.node), prop) not in e.adds

        def leaf(x):
            if x.op == X.Op.Param:
                return cur[prop][x.index - 1] if x.index else progress
            if maps and x.op == X.Op.Read and x.owner.captured and id(x.owner.node) in e.own:
                r = x.owner
                name = _property(r)
                if r.node is self.node and name in _PLACE:
                    return cur[name][r.component]
                if r.frame is None or id(r.frame) not in e.own:  # not in the object's own coordinates
                    return self._carried_read(e, r, before, when)
            return self.capture(e, x)

        known = None if isinstance(progress, X.Expr) else progress
        return [fold(v) for v in X.replace_leaves(e.template(self.node, prop, known), leaf)]

    # -- what earlier moves of the whole object do to what a move read of it
    def _carried(self, e, before, when) -> _Carried | None:
        """What the moves among `before` that take all of `e`'s nodes along have done since `e` found them, in the
        coordinates the node is placed in."""
        whole = tuple(j for j in before if e.nodes.keys() <= j.nodes.keys())
        if not whole:
            return None
        found = self._as_found(e, whole)
        now = self.pose(whole, when)
        linear = _since(self.found, found, now)
        at, was = now["translation"], found["translation"]
        if linear is None:
            return _Carried(None, [less(a, b) for a, b in zip(at, was, strict=True)])
        middle, origin = self._middle(e), self._origin(e, self.node)
        arm = affine_vector(linear, [less(c, add(b, o)) for c, b, o in zip(middle, was, origin, strict=True)], _ORIGIN)
        return _Carried(linear, [less(add(add(a, o), b), c) for a, o, b, c in zip(at, origin, arm, middle, strict=True)])

    def _as_found(self, e, edits) -> dict:
        """Where the node is as `e` captures it, by what `edits` do. What starts among others captures them on its first
        frame, where one that comes in with it has already put the object at the start of its way."""
        out = self.pose(_earlier(edits, e), When(True, e.first))
        if self.clock is None or e.first == self.clock[0]:
            return out
        ids = {*map(id, edits)}
        late = [x for x in self.edits if x.first == e.first and not x.instant and (
            id(x) in ids or e.nodes.keys() <= x.nodes.keys()) and x.jumps(self.node)]
        there = self.pose((*_earlier(edits, e), *late), When(True, e.first))
        return out if any(_is(v, 0.) for v in there["scale"]) else there

    def _origin(self, e, node) -> list:
        """Where the coordinates that `node`'s translation is in have their origin, among those of what holds it: a letter
        stands where its text puts it, and an item of a row where the row does."""
        if not isinstance(node, Glyph) and not isinstance(node.parent, _Container):
            return [0.] * 3
        return [less(a, self.capture(e, node.read("translation", i, captured=True))) for i, a in enumerate(
            self.place(e, node))]

    def _middle(self, e, frame=False) -> list:
        """The middle of the box of what `e` read of its own, as it found it, in `frame`, or in the coordinates the node
        is placed in; where it read none, where the node was."""
        boxes = {}
        for r in sorted(filter(e._own_box, e.reads(self.node)), key=lambda r: r.channel):  # by the anchors, if it read them
            boxes.setdefault(id(r.node), r)
        rs, out = [*boxes.values()], []
        for i in range(3 if rs else 0):
            lo, hi = ([self._read(e, r, i + side) for r in rs] for side in (0, 3))
            low, high = lo[0], hi[0]
            for a, b in zip(lo[1:], hi[1:], strict=True):
                low, high = fold(X.minimum(low, a)), fold(X.maximum(high, b))
            out.append(mul(add(low, high), .5))
        frame = self.node.parent if frame is False else frame
        if rs and rs[0].frame is frame:
            return out
        if not rs:
            out = self._as_found(e, self.edits)["translation"]
        elif (Q := self._above(e, rs[0].frame))[0] is not None:
            out = affine_vector(inverse(Q[0]), [less(a, b) for a, b in zip(out, Q[1], strict=True)], _ORIGIN)
        Q, at = self._above(e, frame)
        return list(out) if Q is None else [add(a, b) for a, b in zip(affine_vector(Q, out, _ORIGIN), at, strict=True)]

    def _read(self, e, r, component):
        return self.capture(e, X.read(replace(r, component=component)))

    def _above(self, e, frame) -> tuple:
        """The linear map and the place that take what the node is placed in to `frame`, as `e` found them; None where
        they are the same."""
        from palladion.mobject.membership import _is_root

        above = self.node.parent
        if above is None or above is frame or _is_root(above) and frame is None:
            return None, _ORIGIN
        at = lambda i: self.capture(e, above.read_world(i, captured=True, frame=frame))  # noqa: E731
        return (np.array([[at(4 * j + i) for j in range(3)] for i in range(3)], dtype=object), [at(12 + i) for i in range(3)])

    def _carried_read(self, e, r, before, when):
        """What `r`, a read of its own object where `e` found it, is once that object has been taken along."""
        found = self._read(e, r, r.component)
        world = r.channel == "world"
        if _property(r) is not None and (_property(r) != "translation" or r.node.parent is not self.node.parent):
            return found
        if (carried := self._carried(e, before, when)) is None:
            return found
        frame = self.node.parent if r.channel == "property" else r.frame
        Q, _ = self._above(e, frame)
        first = r.component // 4 * 4 if world else 0
        axis = (r.component - first) % 3 if not world else r.component - first
        away = carried.away if Q is None else affine_vector(Q, carried.away, _ORIGIN)
        if carried.linear is None:
            return add(found, away[axis]) if axis < 3 and _is_place(r) else found
        if world and not _is_place(r):  # one column of how it is turned and sized
            column = [self._read(e, r, first + i) for i in range(3)]
            return affine_vector(_seen(carried.linear, Q), column, _ORIGIN)[axis] if axis < 3 else found
        if world or r.channel == "property":
            if axis == 3:
                return found
            middle, origin = self._middle(e, frame), [0.] * 3 if world else self._origin(e, r.node)
            arm = [less(add(self._read(e, r, first + i), o), c) for i, (c, o) in enumerate(zip(middle, origin, strict=True))]
            return less(add(add(middle[axis], away[axis]), affine_vector(_seen(carried.linear, Q), arm, _ORIGIN)[axis]),
                        origin[axis])
        if not e.by_its_box(self.node):
            return add(found, away[axis])  # only its middle counts
        middle = self._middle(e, frame)
        then = self._carried(e, before, When(True, e.ends)).linear
        return add(add(middle[axis], away[axis]), self._reach(e, r, np.identity(3) if then is None else then, Q, middle))

    def _reach(self, e, r, linear, Q, middle):
        """How far from `middle` the side of the box that `r` tells of is, with what it is the box of mapped by `linear`,
        a map of the coordinates that `Q` takes to the box's."""
        axis, upper, there = r.component % 3, r.component > 2, _seen(linear, Q)
        row = [(j, fold(there[axis, j])) for j in range(3) if not _is(there[axis, j], 0.)]
        if len(row) == 1:
            (j, k), = row
            if not isinstance(k, X.Expr):
                return mul(k, less(self._read(e, r, j + (3 if upper == (k > 0) else 0)), middle[j]))
            lo, hi = (less(self._read(e, r, j + side), middle[j]) for side in (0, 3))
            return add(mul(k, mul(.5, add(lo, hi))), mul(.5 if upper else -.5, mul(abs(k), less(hi, lo))))
        at = affine_vector(linear, self._middle(e), self.place(e, r.node))
        if Q is not None:
            Q, place = self._above(e, r.frame)
            at = [add(a, b) for a, b in zip(affine_vector(Q, at, _ORIGIN), place, strict=True)]
        return less(self.box(e, r, linear), at[axis])


def _earlier(edits, e) -> tuple:
    """Those of `edits` that what `e` captures where it starts has: an instant is over as another move starts there."""
    return tuple(j for j in edits if j.first < e.first or j.instant and not e.instant and j.first == e.first)


def _property(r) -> str | None:
    return r.node.property_names()[r.property] if r.channel == "property" else None


def _seen(linear, Q):
    """A linear map of the coordinates that `Q` takes to others, in those."""
    if Q is None or all(_is(linear[i, j], 0.) for i in range(3) for j in range(3) if i != j) and _alike(
            linear[0, 0], linear[1, 1]) and _alike(linear[0, 0], linear[2, 2]):
        return linear
    return matmul3(matmul3(Q, linear), inverse(Q))


def _since(start, found, now) -> np.ndarray | None:
    """The linear map from one pose of a node to another, both made of `start`; None where neither its turn nor its size
    changed."""
    same = {p: all(a is b or not isinstance(a, X.Expr) and not isinstance(b, X.Expr) and a == b
                   for a, b in zip(found[p], now[p], strict=True)) for p in _LINEAR}
    if all(same.values()):
        return None
    size = np.diag(np.array([1.] * 3 if same["scale"] else _apart_from("scale", start, found, now), dtype=object))
    even = _alike(size[0, 0], size[1, 1])
    if same["rotation"] and same["angle"] and (even and _alike(size[0, 0], size[2, 2]) or _upright(found)):
        return size
    if same["rotation"] and _upright(found, angle=False) and even:
        return matmul3(_about_out(*_apart_from("angle", start, found, now)), size)
    return matmul3(matmul3(_turn(now), size), _turn(found).T)


def _apart_from(prop, start, found, now) -> list:
    """By how much a node is larger (`scale`) or turned further (`angle`) in one pose than in another. Where what it was
    at the start says nothing of that, it isn't in the answer."""
    where = {id(e): i for i, e in enumerate(start[prop]) if isinstance(e, X.Expr)}
    grows = prop == "scale"
    by = (lambda a, b: mul(a, 1. / b) if not isinstance(b, X.Expr) else fold(a / b)) if grows else less
    if where:
        plain = [[fold(v) for v in X.replace_leaves(pose[prop], lambda e: float(grows) if id(e) in where else None)]
                 for pose in (found, now)]

        def at(some, exprs):
            return _numbers(exprs, some.leaf)

        def alone(some) -> bool:
            first = [some.leaf(e) if isinstance(e, X.Expr) else e for e in start[prop]]
            return not any(_apart(at(some, pose[prop]), [a * b if grows else a + b for a, b in zip(
                at(some, rest), first, strict=True)]).any() for pose, rest in zip((found, now), plain, strict=True))

        if all(alone(_Some(seed)) for seed in (1, 2)):
            return [by(b, a) for a, b in zip(*plain, strict=True)]
    return [by(b, a) for a, b in zip(found[prop], now[prop], strict=True)]


def _upright(pose, angle=True) -> bool:
    return all(_is(v, 0.) for v in (*pose["rotation"][:3], *(pose["angle"] if angle else ())))


def _about_out(angle) -> np.ndarray:
    c, s = (X.cos(angle), X.sin(angle)) if isinstance(angle, X.Expr) else (math.cos(angle), math.sin(angle))
    return np.array([[c, mul(-1., s), 0.], [s, c, 0.], [0., 0., 1.]], dtype=object)


def _turn(pose) -> np.ndarray:
    about = _about_out(pose["angle"][0])
    return about if _upright(pose, angle=False) else matmul3(matrix(pose["rotation"]), about)



# -- the clips of a timeline ----------------------------------------------------------------------
class Moves:
    """The clips that say where a node stands, as the compile writes them, and those made of the ones that overlap."""

    def __init__(self):
        self.written = {}  # (id(node), property) -> [(item, change, interval, clip, fn)]
        self.instants = {}  # id(interval) -> those of the frame's instants it is one with: they move one node in no order
        self.trackers = []  # what `_Held` writes
        self.order = None  # which of two the script puts first, made when it is asked

    def record(self, compiler, c, interval, clip, fn) -> None:
        self.written.setdefault((id(c.node), c.prop), []).append((compiler.current, c, interval, clip, fn))

    def make_one(self, compiler) -> None:
        """Writes the moves of each node that overlap as one clip of each property."""
        known = {}

        def in_turn(a, b) -> bool:
            key = id(a), id(b)
            if key not in known:
                known[key] = a is not b and compiler.before(a, b)
            return known[key]

        crossed = {}
        for (nid, _), clips in self.written.items():
            if any(not in_turn(a[0], b[0]) for a, b in zip(clips, clips[1:])):  # each before the next: all are in turn
                crossed[nid] = clips[0][1].node
        returns = compiler.returns
        for (nid, _), clips in self.written.items() if returns.later else ():
            node = clips[0][1].node
            if any(returns.finds(x, node) or returns.of(x, node) is not None for item, c, *_ in clips for x in c.by or (item,)):
                crossed[nid] = node
        edits = self._edits(compiler) if crossed else None
        if edits is None:
            return  # or nothing says when they play, and the engine judges them
        held, spans, posed = {}, {}, _Posed(compiler)
        for nid, node in crossed.items():
            for run in _runs([e for e in edits if nid in e.nodes], in_turn, nid):
                if any(nid in e.back or nid in e.until or e.left_out for e in run) or any(
                        _meet(a, b) and any((nid, p) in a.values and (nid, p) in b.values for p in _PLACE)
                        for i, a in enumerate(run) for b in run[:i]):
                    self._write(compiler, node, run, held, spans, posed)
        for inputs in held.values():
            inputs.write()
            self.trackers += [t for t, _ in inputs.reads[::2]]

    def _edits(self, compiler) -> list | None:
        """What every animation does to where its nodes stand; None where nothing says when one plays."""
        listed = {id(x): i for i, x in enumerate(compiler.items)}
        solved, returns = compiler._frames(need=False), compiler.returns
        found, frames, leaving = {}, {}, []
        for clips in self.written.values():
            for item, c, interval, _, fn in clips:
                by = c.by or (item,)
                key = id(item), id(interval), tuple(map(id, by)), c.window
                if key not in found:
                    if id(interval) not in frames:
                        frames[id(interval)] = _frames(compiler, item, interval, solved)
                    if (at := frames[id(interval)]) is None:
                        return None
                    found[key] = Edit(item, interval, *at, by=by, window=c.window,
                                      index=min(listed.get(id(x), len(listed)) for x in by))
                if returns.finds(by[0], c.node) and ends_as_it_starts(c):
                    found[key].nodes[id(c.node)] = c.node
                    found[key].left_out.add((id(c.node), c.prop))
                    continue
                if (later := returns.of(by[0], c.node)) is not None:  # it isn't taken off, so it isn't put back as it was
                    leaving.append((found[key], c.node, later))
                    fn = lambda p, *cur, c=c: tuple(c.value(p, cur))  # noqa: E731
                found[key].takes(c.node, c.prop, fn, adds=c.adds)
                if c.stops is not None:
                    found[key].stops[id(c.node)] = c.stops
        for e, node, later in leaving:
            its = next((x for x in found.values() if x.by[0] is later), None)
            if its is None:
                when = returns.when(later)
                found[later] = its = Edit(later, compiler._timed(later), when.first, when.last, window=when.window,
                                          index=compiler.listed(later))
            its.nodes[id(node)] = node
            if getattr(later, "remover", False):
                e.until[id(node)] = its.last
            else:
                e.back[id(node)] = its
        return [*found.values()]

    def _write(self, compiler, node, run, held, spans, posed) -> None:
        first, last = min(e.first for e in run), max(e.last for e in run)

        def over(e):
            if id(e.interval) not in held:
                held[id(e.interval)] = _Held(compiler, e.interval, e.item.site)
            return held[id(e.interval)]

        def capture(e, x):
            if x.op not in (X.Op.Read, X.Op.Time) or (e.first, e.last) == (first, last) or (
                    e.first == first and x.op == X.Op.Read and x.owner.captured):
                return x
            return over(e).read(x)

        def start(node, prop):
            mine = {id(w[3]) for w in self.written.get((id(node), prop), ()) if any(w[2] is e.interval for e in run)}
            base = _components(node.base(prop))
            if not any(isinstance(v, X.Expr) for v in base) and all(id(c) in mine for c in node.clips(prop)):
                return tuple(map(float, base))  # nothing else moves it
            return tuple(node.read(prop, i, captured=True) for i in range(len(base)))

        def place(e, n):
            if isinstance(n, Glyph) or isinstance(n.parent, _Container):
                return [capture(e, n.read_world(12 + i, captured=True, frame=n.parent)) for i in range(3)]
            return [capture(e, n.read("translation", i, captured=True)) for i in range(3)]

        for frame in sorted({e.first for e in run if e.instant}):
            self._at_once(compiler, [e for e in run if e.instant and e.first == frame])
        made = Together(node, run, SimpleNamespace(start=start, capture=capture, place=place, box=lambda e, r, linear: capture(
            e, posed.box(e, r, linear)), done=lambda e: over(e).read(_ONE) > 0.), (first, last))
        for e in run:
            if (still := e.stops.get(id(node))) is not None:
                made.stops.update({id(x): e.begins for x in run if x.item is still or any(w is still for w in x.by)})
        final = made.pose()
        for prop in _PLACE:
            clips = [w for w in self.written.get((id(node), prop), ()) if any(w[2] is e.interval for e in run)]
            mine = [e for e in made.edits if (id(node), prop) in e.values]
            without = {(id(e.item), e.by) for e in run if (id(node), prop) in e.left_out}
            for w in clips if without else ():
                if (id(w[0]), w[1].by or (w[0],)) in without:
                    node.drop_clip(w[3])
                    clips = [x for x in clips if x is not w]
            if without:
                records = compiler.written[id(node), prop]
                compiler.written[id(node), prop] = [r for r in records if (id(r[0]), r[1]) not in without]
            if not mine or len(mine) == 1 and id(mine[0]) not in made.stops and not mine[0].until and all(
                    a is b for a, b in zip(final[prop], made._applied(mine[0], (), made.found, NOW)[prop], strict=True)):
                continue  # one move alone says what it is, by its own clip
            during = next((e.interval for e in run if (e.first, e.last) == (first, last)), None)
            if during is None:
                key = tuple(sorted({id(e.interval) for e in run}))
                if key not in spans:
                    spans[key] = compiler._span([(e.item, e.interval) for e in sorted(run, key=lambda e: e.first)],
                                                compiler._frames(need=False))
                during = spans[key]
            here = {id(e): i for i, e in enumerate(made.found[prop]) if isinstance(e, X.Expr)}
            for *_, clip, _ in clips:
                node.drop_clip(clip)

            def fn(p, *cur, exprs=final[prop], here=here):
                return X.replace_leaves(exprs, lambda e: p if e.op == X.Op.Param else cur[here[id(e)]] if id(e) in here else None)

            compiler._exprs(node.progress(prop, fn, during=during, site=mine[-1].item.site))
            by = tuple(dict.fromkeys(w for e in mine for w in e.by))
            records = compiler.written[id(node), prop]
            gone = {id(e.item) for e in mine}
            at = next(i for i, r in enumerate(records) if id(r[0]) in gone)
            compiler.written[id(node), prop] = [r for r in records[:at] if id(r[0]) not in gone] + [
                (mine[0].item, by, None, None)] + [r for r in records[at:] if id(r[0]) not in gone]


    def _at_once(self, compiler, instants) -> None:
        """Instants of one frame find the state before all of them, and are taken as the script has them."""
        there = {id(e.interval) for e in instants}
        for x in [*there]:
            there |= self.instants.get(x, set())
        self.instants.update(dict.fromkeys(there, there))
        if len(instants) > 1:
            from .order import Order

            self.order = self.order or Order(compiler.root_item, compiler.core, {})
            left = instants
            while left:
                now = [e for e in left if not any(self.order.before(x.item, e.item) for x in left if x.item is not e.item)] or left
                left = [e for e in left if e not in now]
                for e in left:
                    e.step += 1


def _frames(compiler, item, interval, solved) -> tuple | None:
    """The frames an interval runs over; None where neither the solve nor the timeline alone says."""
    from . import solve

    if solved is not None:
        return compiler._interval_frames(interval, solved)
    try:
        return tuple(compiler._windows_frame(item, interval, at) for at in ("start", "end"))
    except solve.WindowsRouteUnanswered:
        return None


def _meet(a, b) -> bool:
    """Whether two moves share a moment."""
    if a.interval is b.interval or (a.first, a.last) == (b.first, b.last):
        return True
    first, last = max(a.first, b.first), min(a.last, b.last)
    return first < last or first == last and (a.first < first < a.last or b.first < first < b.last)


def _runs(edits, in_turn, node) -> list:
    """The moves of one node (its id) in groups with no moment between them in which none goes on."""
    def on(e, first) -> bool:
        """Whether something later has what `e` did as its object left, and hasn't yet begun, or ended, by then."""
        return node in e.back and e.back[node].first >= first or e.until.get(node, 0) > first

    out = []
    for e in sorted(edits, key=lambda e: (e.first, e.last, e.index)):
        if out and any(on(x, e.first) or _meet(x, e) and not in_turn(x.item, e.item) for x in out[-1]):
            out[-1].append(e)
        else:
            out.append([e])
    return out


class _Held:
    """What moves that start after the first ones, or end before the last, read: taken over their own interval, and
    held from its end."""

    def __init__(self, compiler, interval, site):
        self.compiler, self.interval, self.site = compiler, interval, site
        self.reads, self.of = [], {}

    def read(self, x):
        if id(x) not in self.of:
            i = len(self.reads)
            if i % 2 == 0:
                self.tracker = Tracker()
                self.tracker.site = self.site
            self.reads.append((self.tracker, x))
            self.of[id(x)] = self.tracker.read("value", i % 2)
        return self.of[id(x)]

    def write(self) -> None:
        for i in range(0, len(self.reads), 2):
            pair = [x for _, x in self.reads[i:i + 2]]
            a, b = pair if len(pair) == 2 else (*pair, 0.)
            self.compiler._exprs(self.reads[i][0].progress("value", lambda p, *_, a=a, b=b: (a, b), during=self.interval,
                                                           site=self.site))


class _Posed:
    """What nodes are when they are turned as they will be: hidden copies of what they draw, each as its node is at any
    moment but mapped once more, for a move to a place to know the box its object will have there."""

    def __init__(self, compiler):
        self.compiler, self.made = compiler, {}

    def box(self, e, r, linear):
        """The read `r` of a box, with its node mapped by `linear`, a map of the coordinates that node is placed in."""
        if r.frame is not None or any(isinstance(fold(v), X.Expr) for v in linear.reshape(-1)):
            raise OverlapRefused(
                "MANIM_FORM_UNSUPPORTED", f"{type(e.item).__name__} puts an object at a place by its box while another "
                "animation turns it: how large it will be there is known only as the film plays. Play the two in a Sequential",
                *(e.item.site or (None, None))[:2])
        node, turn = r.node, tuple(round(float(v), 12) for v in linear.reshape(-1))
        if (id(node), turn) not in self.made:
            letter = isinstance(node, Glyph)  # which has its place only in its text, beside every other letter of it
            top = node.parent if letter else node
            whole = letter and self.made.get((id(top), turn, "letters")) or self._copy(top)
            if letter:
                self.made[id(top), turn, "letters"] = whole
            copy = whole.children[next(i for i, n in enumerate(top.children) if n is node)] if letter else whole
            edit_live(copy, linear, _components(copy.base("translation")))
            self.made[id(node), turn] = copy
        return X.read(replace(r, node=self.made[id(node), turn]))

    def _copy(self, node):
        """A copy of `node`, in groups that stand as what holds it does."""
        root = self.compiler.core.root
        copy = out = node.copy(keep_clip=lambda c: c.prop is not Node.visible and c.prop.name not in _PLACE)
        for old, new in zip(_subtree(node), _subtree(copy), strict=True):
            self._pose_as(new, old)
        above = node.parent
        while above is not None and above is not root:
            held = Group()
            self._pose_as(held, above)
            out, above = held.add(out), above.parent
        out.visible = False
        root.add(out)
        return copy

    @staticmethod
    def _pose_as(new, old) -> None:
        for prop in _PLACE:
            value = _components(old.base(prop))
            if old.clips(prop) or any(isinstance(v, X.Expr) for v in value):
                value = tuple(old.read(prop, i) for i in range(len(value)))
            setattr(new, prop, value if len(value) > 1 else value[0])
