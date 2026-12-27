"""Moves of one object that overlap in time, made one.

A clip starts from the value it finds and holds the end it reaches, so the engine takes one clip of a property at a
time. Where moves of one node overlap, what they say together is worked out here and written as one clip of each
property.

They are taken in the order they start, by the frame. Of two that start together the move of a part comes before that of
the whole, which carries its parts, and else the one written first. What leaves its object as it found it, an accent or an
entrance, is taken after all that lasts: it rides on them, about the box of the moment, and no place or size is worked out
from where or how large it has its object for the moment, its own or a whole's that it is a part of (`Moves._passing`). Each
is a map of the placement that those before it give at the same moment, so two shifts add up, and a turn
goes on while its object walks. Three things follow.

- What a move read of its own object where it started (the middle it turns about, how large it is) goes on with what the
  earlier moves of that whole object do (`Together._carried`). What the parts do by themselves meanwhile does not shift
  the middle of the whole.
- A move to a place ends there, whatever the earlier ones did. The box it is placed by is the one its object has at that
  end.
- An earlier move that is still running then goes on from there by what it has left: it turns and sizes about the middle
  where its object now stands, and takes that the rest of its way (`Together._going_on`).

A place, a turn or a size that follows a value is moved by an edit of what it follows (`mapped.py`), each by what it found
alone. So that edit is taken only where the others change nothing of what it does (`Edit.free_of`), and refused else.

What an object did as it was leaving goes back where it comes in again before it is gone (`takeover.Returns`), and the
entrance's own way in is left out.

What an edit does is asked of its values, on numbers (`Edit`), never told from what it was written by. Other clips are
left as they are written.
"""

from __future__ import annotations

import math
from collections import namedtuple
from dataclasses import replace
from fractions import Fraction
from functools import partial
from types import SimpleNamespace

import numpy as np

from palladion import expr as X
from palladion.core.nodes import FROM_CURRENT, Glyph, Group, Node, Tracker, _Container
from palladion.core.properties import linear_part
from palladion.core.timing import nearest_frame
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import (_alike, _is, add, affine_vector, edit_live, inverse, lean_matrix, leans, less, matmul3,
                                      matrix, mul)
from palladion.mobject.values import fold
from palladion.rate import smooth

from .composition import _called
from .mapped import (_CLOCK, _PLACE, _apart, _components, _is_place, _Moved, _named, _numbers, _Some, _travels,
                     ends_as_it_starts)
from .presence import _read_targets, _subtree

_LINEAR = _PLACE[1:]
_UNDONE = ("OVERRIDE", "OFFSET")  # the clips that let go of a property at their end
_NEAR = 1e-12  # of a move's length: a clock made of another's ends no later than its own would
_ORIGIN = (0., 0., 0.)
_ONE = X.const(1.)

# The frame `frame`, or (not `at`) any moment until then; with a `since`, from there on, so that what is over by then is
# over, and what starts at `frame` has not begun.
When = namedtuple("When", "at frame since", defaults=(-math.inf,))
NOW, END = When(False, math.inf), When(True, math.inf)
_Carried = namedtuple("_Carried", "linear away")  # how what a move read has been mapped, and how far its middle went


class OverlapRefused(DiagnosticError, NotImplementedError):
    """What moves of one object that overlap cannot do together, at the author's line."""


def _exactly(frame):
    """A moment within a clip as a fraction of a frame, so that two that are one moment are equal: a rate that is not
    linear gives it only near enough."""
    return Fraction(round(frame * 10 ** 6), 10 ** 6) if isinstance(frame, float) else frame


class _Anywhere(_Moved):
    """Numbers for what an edit reads, of one state of the scene that agrees with itself, with every node somewhere; and
    of the same state once `moved`, `{id(node): (node, {property: which components})}`, has gone elsewhere by amounts of
    their own. `turned`: each node is turned and sized as it was made, which what edits it can go by."""

    def __init__(self, seed, moved=None, turned=False):
        def base(node, name):
            given = _components(node.base(name))
            if node.parent is None and not isinstance(node, Tracker) or turned and name in _LINEAR and not any(
                    isinstance(v, X.Expr) for v in given):
                return given  # the scene itself stands still
            return (FROM_CURRENT,) * len(given)

        def goes(which):
            return SimpleNamespace(value=lambda p, cur: [None if w else x for w, x in zip(which, cur, strict=True)])

        super().__init__({i: (n, {p: goes(w) for p, w in does.items()}) for i, (n, does) in (moved or {}).items()},
                         base, (), seed)

    def prop(self, node, name) -> tuple:
        key = id(node), name
        if key not in self.props:
            self.clocks = (id(node),)  # what other clips do to it isn't asked
            pair = super().prop(node, name)
            if name == "rotation":
                pair = tuple(q / np.linalg.norm(q) for q in pair)
            elif name == "skew":  # in the plane: an edit that is written for one says nothing else of any other
                deep = pair[0] * (0., 1., 1.)
                pair = pair[0] - deep, pair[1] - deep
            self.props[key] = pair
        return self.props[key]

    def leaf(self, node, prop, p, k=0):
        """For a template of the edit of `node`'s `prop` at progress `p`, before (`k` 0) and after it has all gone."""
        cur = self.prop(node, prop)[k]

        def leaf(e):
            if e.op == X.Op.Param:
                return cur[e.index - 1] if e.index else p
            if e.op == X.Op.Read and getattr(e.owner, "channel", None) is not None:
                return self.read(e.owner)[k]
            return self.some.leaf(e)

        return leaf


class Edit:
    """What one animation does to where its nodes stand: `values[id(node), property]` is `fn(p, *current)` of its clip's
    progress. The clip runs from frame `first` to `last`; `window` is the part of it that is this animation's own
    (another member of its group may start later or end earlier)."""

    def __init__(self, item, interval, first, last, *, by=(), index=0, window=(0, 1)):
        self.item, self.interval, self.by, self.index = item, interval, by or (item,), index
        self.first, self.last, self.window = first, last, window
        self.begins, self.ends = (_exactly(first + w * (last - first)) for w in window)
        self.starts = nearest_frame(self.begins)  # as the solve has what starts there by itself
        self.nodes, self.values, self.adds = {}, {}, set()
        self.alone = {}  # (id(node), property) -> how that is written, where not by a clip that holds its end
        self.stops = {}  # id(node) -> the writer whose moves of it stand still from this one's start
        self.step = 0  # of an instant: how many of its frame's the script plays before it, one after another
        self.back, self.until = {}, {}  # id(node) -> of one that was leaving: the entrance over which what it did goes
        # back; the frame on which a later leaving takes the node off, where all of it does at once
        self.then = {}  # id(node) -> that entrance or leaving
        self.left_out = set()  # (id(node), property) of an entrance's own way in, where its object is still there
        self.forget()

    def forget(self) -> None:
        """What it is asked is found anew: its values say something else now."""
        self._own, self._templates, self._kinds = None, {}, {}

    def takes(self, node, prop, fn, adds=False, alone=None) -> None:
        self.nodes[id(node)] = node
        self.values[id(node), prop] = fn
        if adds:
            self.adds.add((id(node), prop))
        if alone is not None:
            self.alone[id(node), prop] = alone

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
    def _does(self, node, prop, at) -> np.ndarray:
        """Which components of `prop` it changes, at any progress of `at`."""
        out = np.zeros(getattr(type(node), prop).components, dtype=bool)
        for seed, p in enumerate(at):
            there = _Anywhere(seed)
            out |= _apart(_numbers(self.template(node, prop), there.leaf(node, prop, p)), there.prop(node, prop)[0])
        return out

    @property
    def returns(self) -> bool:
        """Whether it leaves its nodes as it found them, as an accent and an entrance do. What comes in another's place
        (the way of a `ReplacementTransform`, which only adds) is where it belongs then: what holds it takes it along."""
        if "returns" not in self._kinds:
            self._kinds["returns"] = not self.adds and not any(
                self._does(self.nodes[n], p, (1.,)).any() for n, p in self.values if n not in self.back and n not in self.until)
        return self._kinds["returns"]

    @property
    def over(self):
        """The frame from which it is as if its nodes had never been elsewhere, or stays as it is."""
        return max((self.last, *self.until.values(), *(e.last for e in self.back.values())))

    def changes(self, node) -> dict:
        """What it changes of where `node` stands: `{property: which components}`."""
        key = "changes", id(node)
        if key not in self._kinds:
            found = {p: self._does(node, p, _CLOCK) for n, p in self.values if n == id(node)}
            self._kinds[key] = {p: which for p, which in found.items() if which.any()}
        return self._kinds[key]

    def free_of(self, other, node, prop) -> bool:
        """Whether it changes `node`'s `prop` by the same whatever `other` does to the nodes they share."""
        moved = {i: (n, other.changes(n)) for i, n in other.nodes.items() if i in self.own or i in self.nodes}
        out = self.template(node, prop)
        for seed, p in enumerate(_CLOCK):
            there = _Anywhere(seed, moved)
            by = [_numbers(out, there.leaf(node, prop, p, k)) - there.prop(node, prop)[k] for k in (0, 1)]
            if _apart(*by).any():
                return False
        return True

    def as_one(self, nodes) -> bool:
        """Whether it takes all of `nodes` along as one body, and not each by a map of its own: members that start one
        after another, or are put in a row."""
        key = "as one", frozenset(nodes)
        if key not in self._kinds:
            self._kinds[key] = len(nodes) < 2 or all(self._one_map(nodes.values(), seed, p) for seed, p in enumerate((.3, .7)))
        return self._kinds[key]

    def _one_map(self, nodes, seed, p) -> bool:
        there, first = _Anywhere(seed, turned=True), None
        for n in nodes:
            m = self.takes_to(n, there, p)
            first = m if first is None else first
            if not same_way(m, first):
                return False
        return True

    def spans(self, nodes) -> list[float] | None:
        """Two moments of its progress in each of the spans between which what it does to one of `nodes` goes another way: a
        member of its group begins or ends there, or a rate says so. Within one the values are of one formula, so two maps that are
        one at such moments, wherever things stand, are one in all of it. None where that can't be told from what it is written by."""
        turns, seen = {0.0, 1.0}, set()
        stack = [e for n in nodes for prop in _PLACE if (id(n), prop) in self.values for e in self.template(n, prop)]
        while stack:
            if id(e := stack.pop()) in seen or not e.has_param:
                continue
            seen.add(id(e))
            stack += e.args
            if e.op in _BREAKS and (found := _turns(*(e.args if len(e.args) == 2 else (e.args[0], X.const(0.0))))) is not None:
                turns |= found
            elif e.op in _BREAKS or e.op in _UNTOLD:
                return None
        ends = sorted(turns)
        return [a + (b - a) * share for a, b in zip(ends, ends[1:]) if b - a > 1e-9 for share in (.31, .73)]

    def at(self, n, prop, there, p) -> np.ndarray:
        """What it makes of `n`'s `prop` at progress `p`, `there` being where all stands."""
        return _numbers(self.template(n, prop), there.leaf(n, prop, p)) if (id(n), prop) in self.values else there.prop(n, prop)[0]

    def takes_to(self, n, there, p) -> np.ndarray:
        """The map of the scene by which it takes `n` along."""
        here, now = there.world(n, n.parent)[0], np.identity(4)
        place, turn, (angle,), *rest = (self.at(n, prop, there, p) for prop in _PLACE)
        now[:3, :3] = linear_part(turn, angle, *rest)
        now[:3, 3] = here[:3, 3] + place - there.prop(n, "translation")[0]
        above = there.world(n.parent, None)[0]
        return above @ now @ np.linalg.inv(above @ here)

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
        """Numbers for a template at its end, with its object found elsewhere (`k`), or, where it is a size, that larger: one
        that comes from the box, which it reads as it is at its end, goes on from there by itself."""
        def leaf(e):
            if e.op == X.Op.Param and (e.index == 0 or e.index > n):
                return k * some(("away", e.index - n)) if e.index else 1.
            v = some.leaf(e)
            if prop != "scale":
                return v + k * some(("away", e.index)) if e.op == X.Op.Param else v
            return v * (1 + k) if e.op == X.Op.Param else v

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


_BREAKS = (X.Op.Min, X.Op.Max, X.Op.Abs, X.Op.Lt, X.Op.Le, X.Op.Eq)
_UNTOLD = (X.Op.Floor, X.Op.Ceil, X.Op.Mod, X.Op.Loop, X.Op.LoopResult, X.Op.Sampled, X.Op.Column, X.Op.Field, X.Op.Random)


def _turns(a, b) -> set | None:
    """The progresses between 0 and 1 at which `a` is `b`; None where that hangs on more than the progress."""
    more = []
    X.replace_leaves((a, b), lambda e: more.append(e) if e.op != X.Op.Const and (e.op != X.Op.Param or e.index) else None)
    if more:
        return None

    def apart(p) -> float:
        one, other = _numbers((a, b), lambda e: p)
        return one - other

    out, steps = set(), [k / 64 for k in range(65)]
    for low, high in zip(steps, steps[1:]):
        first, last = apart(low), apart(high)
        out |= {p for p, v in ((low, first), (high, last)) if v == 0.0}
        if first * last < 0.0:
            for _ in range(50):
                middle = (low + high) / 2
                low, high = (middle, high) if apart(middle) * first > 0.0 else (low, middle)
            out.add(high)
    return out


def same_way(a, b) -> bool:
    """Whether two maps of the scene are one."""
    return np.allclose(a, b, rtol=1e-6, atol=1e-6)


def in_order(edits) -> list:
    """The edits as they are taken: those that last before those that don't, each by where they begin, and of those that
    begin together an instant first, a part's before that of what holds it, else as written."""
    def begins(e):
        return e.returns, e.starts, not e.instant, e.step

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
    the node is; and `begun(edit)`, whether one that starts amid the others has. Everything is a number where these are."""

    def __init__(self, node, edits, found, clock=None):
        self.node, self.edits, self.clock, self.of = node, tuple(in_order(edits)), clock, found
        self.capture, self.box, self.place = found.capture, found.box, found.place
        self.found = {p: tuple(found.start(node, p)) for p in _PLACE}
        self.known, self.others = {}, {}
        self.goes_on = set()  # the ids of the edits that turn or size about the middle of their object though they read none
        self.stops = {}  # id(edit) -> the frame from which it stands still here
        for e in edits:
            if (still := e.stops.get(id(node))) is not None:
                self.stops.update({id(x): e.begins for x in edits if x.item is still or any(w is still for w in x.by)})
            if id(node) in e.back:
                self.stops[id(e)] = min(e.back[id(node)].begins, self.stops.get(id(e), math.inf))

    # -- the clocks
    def _progress(self, e, when):
        now, node = self._ran(e, when), id(self.node)
        if (back := e.back.get(node)) is not None:
            lo, hi = back.window
            along = self._ran(back, when)
            return fold(now * (1. - smooth(along if (lo, hi) == (0, 1) else X.clip(
                (along - float(lo)) / max(float(hi - lo), 1e-9), 0., 1.))))
        if (until := e.until.get(node)) is not None:
            if when.at:
                return 0. if when.frame >= until else now
            first, last = self.clock
            return X.where(X.param() * ((last - first) * (1 + _NEAR)) >= until - first, 0., now)
        return now

    def _ran(self, e, when):
        """How far `e` is by its own clock."""
        limit = min(when.frame, self.stops.get(id(e), math.inf))
        share = float(limit >= e.first if e.instant else min(max((limit - e.first) / (e.last - e.first), 0), 1))
        if when.at or min(e.ends, limit) <= when.since or e.instant and self.clock != (e.first, e.last):
            return share
        first, last = self.clock
        if (e.first, e.last) == (first, last):
            now = X.param()
        else:
            now = X.clip((X.param() * ((last - first) * (1 + _NEAR)) + (first - e.first)) / (e.last - e.first), 0., 1.)
        return now if share == 1. else X.minimum(now, share)

    # -- where the node is
    def pose(self, edits=None, when=NOW) -> dict:
        """What `edits` (all of them by default), one on another, make of the node, by property."""
        over = when.frame if when.at else when.since  # by then nothing is left of what leaves its nodes as it found them
        edits = tuple(e for e in (self.edits if edits is None else edits) if not e.returns or e.over > over or id(e) in self.stops)
        key = tuple(map(id, edits)), when
        if key not in self.known:
            out = self.found
            if edits:
                before, e = edits[:-1], edits[-1]
                out = self.pose(before, when)
                if (e.first if when.at else e.begins) < when.frame or e.instant and e.first == when.frame and when.since < 0:
                    out = self._applied(e, before, out, when)
            self.known[key] = out
        return self.known[key]

    def _applied(self, e, before, cur, when) -> dict:
        out = dict(cur)
        goes_on = [j for j in before if min(j.ends, self.stops.get(id(j), math.inf)) > e.ends] if when.frame > e.ends else []
        for prop in (*_LINEAR, "translation"):
            if (id(self.node), prop) not in e.values:
                continue
            new = self._value(e, prop, before, cur, when)
            placed = e.placed(self.node, prop)
            if goes_on and placed.any():  # that comes on top of where this one ends
                then = When(when.at, e.ends)
                if prop == "translation":
                    left = self._going_on(e, before, goes_on, when, then)
                else:
                    held = self.pose(before, then)[prop]
                    left = [mul(a, _ratio(x, h)) if prop == "scale" else add(a, less(x, h)) for a, x, h in zip(
                        self.pose((*before, e), then)[prop], cur[prop], held, strict=True)]
                new = [x if still else v for v, still, x in zip(new, placed, left, strict=True)]
            if not when.at and e.first > max(self.clock[0], when.since):
                new = [v if v is x else X.where(self.of.begun(e), v, x) for v, x in zip(new, cur[prop], strict=True)]
            out[prop] = tuple(new)
        return out

    def _going_on(self, e, before, goes_on, when, then) -> list:
        """Where the node is once `e` has put its object at a place, by its end (`then`): as it would be without `e`, but as
        `e` has it turned and sized, about where the middle of `e`'s object goes from there. The earlier moves that go on
        turn and size their own object about the middle where that now stands, and take it the rest of its way."""
        def stands(j, edits, at):
            carried = self._carried(j, edits, at)
            return self._middle(j) if carried is None else [add(c, d) for c, d in zip(self._middle(j), carried.away, strict=True)]

        goes_on = [j for j in goes_on if e.nodes.keys() <= j.nodes.keys()]  # of a part: where that is without `e` says it
        same = {id(j) for j in goes_on if j.nodes.keys() == e.nodes.keys() and self._boxes(e)}  # about this very middle
        turns = {id(j): self._turns_on(e, j, before[:before.index(j)], when, then) for j in goes_on if id(j) not in same}
        self.goes_on |= {i for i, by in turns.items() if by is not None}
        middle = stands(e, (*before, e), then)
        about = {id(j): stands(j, (*before, e), then) for j in goes_on if id(j) in turns}
        for i, j in enumerate(goes_on):
            by, had, its = turns.get(id(j)), before[:before.index(j)], e if id(j) in same else j
            way = [less(less(a, b), less(c, d)) for a, b, c, d in zip(*(
                stands(its, edits, at) for at in (when, then) for edits in ((*had, j), had)), strict=True)]

            def rest(x, about=about.get(id(j)), by=by, way=way):
                x = x if by is None else [add(c, d) for c, d in zip(about, affine_vector(by, [
                    less(a, c) for a, c in zip(x, about, strict=True)], _ORIGIN), strict=True)]
                return [add(a, d) for a, d in zip(x, way, strict=True)]

            middle = rest(middle)
            about.update({id(k): rest(about[id(k)]) for k in goes_on[i + 1:] if id(k) in about and k.nodes.keys() <= j.nodes.keys()})
        there, origin = self.pose(before, when), self._origin(e, self.node)
        arm = [less(add(x, o), c) for x, o, c in zip(there["translation"], origin, stands(e, before, when), strict=True)]
        if (by := _since(self.found, *self._its_own(e, before, (None, when)), e)) is not None:
            arm = affine_vector(by, arm, _ORIGIN)
        return [less(add(c, a), o) for c, a, o in zip(middle, arm, origin, strict=True)]

    def _turns_on(self, e, j, had, when, then):
        """How `j`, which moves more than `e` does, turns and sizes that once `e` has put its own object at a place."""
        found, now = self._its_own(j, had, (then, when))
        if _flat(found):
            raise OverlapRefused(
                "MANIM_FORM_UNSUPPORTED", f"{_called(e.item)} puts a part of what {_called(j.item)} has flat on that frame at a "
                "place: nothing there says how far from the middle that is to go on. Let the one end a frame sooner or later, or "
                "play the two in a Sequential", *(e.item.site or (None, None))[:2])
        return _since(self.found, found, now, j)

    def _its_own(self, e, before, moments) -> list:
        """The turn and the size that `e` gives the node at `moments` (None: before it), were that as large as its points
        are: what others have flat for a moment, `e` still sizes."""
        out = []
        for when in moments:
            cur = self.pose(before, moments[-1])
            if not e.placed(self.node, "scale").any():
                cur = {**cur, "scale": (1.,) * 3}
            out.append(cur if when is None else {**cur, **{
                p: tuple(self._value(e, p, before, cur, when)) for p in _LINEAR if (id(self.node), p) in e.values}})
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
        coordinates the node is placed in; and what others had done by then is undone."""
        seen, whole = (tuple(j for j in js if e.nodes.keys() <= j.nodes.keys()) for js in (_earlier(self.edits, e), before))
        if not seen and not whole:
            return None
        found, now = self.pose(seen, When(True, e.first)), self.pose(whole, when)
        linear = _since(self.found, found, now, e)
        at, was = now["translation"], found["translation"]
        if linear is None:
            return _Carried(None, [less(a, b) for a, b in zip(at, was, strict=True)])
        middle, origin = self._middle(e), self._origin(e, self.node)
        arm = affine_vector(linear, [less(c, add(b, o)) for c, b, o in zip(middle, was, origin, strict=True)], _ORIGIN)
        return _Carried(linear, [less(add(add(a, o), b), c) for a, o, b, c in zip(at, origin, arm, middle, strict=True)])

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
        rs = self._boxes(e)
        out = [_mid([[self._read(e, r, i + side) for r in rs] for side in (0, 3)]) for i in range(3 if rs else 0)]
        frame = self.node.parent if frame is False else frame
        if rs and rs[0].frame is frame:
            return out
        if not rs:
            out = self.pose(_earlier(self.edits, e), When(True, e.first))["translation"]
        elif (Q := self._above(e, rs[0].frame))[0] is not None:
            out = affine_vector(inverse(Q[0]), [less(a, b) for a, b in zip(out, Q[1], strict=True)], _ORIGIN)
        Q, at = self._above(e, frame)
        return list(out) if Q is None else [add(a, b) for a, b in zip(affine_vector(Q, out, _ORIGIN), at, strict=True)]

    def _boxes(self, e) -> list:
        """One read of each box of its own that says where `e` found the node's object."""
        boxes = {}
        for r in sorted(filter(e._own_box, e.reads(self.node)), key=lambda r: r.channel):  # by the anchors, if it read them
            boxes.setdefault(id(r.node), r)
        if not boxes and id(e) in self.goes_on:
            return [n.read_box("anchor", 0, captured=True).owner for n in e.nodes.values()]
        return [*boxes.values()]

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
        if e.returns and when == NOW:  # before and after it does nothing
            when = When(False, max(e.ends, e.over) if e.back or e.until else e.ends, e.begins)
        found = self._read(e, r, r.component)
        world = r.channel == "world"
        if _property(r) is not None and (_property(r) != "translation" or r.node.parent is not self.node.parent):
            return found
        frame = self.node.parent if r.channel == "property" else r.frame
        if any(not j.as_one(e.nodes) for j in {*before, *_earlier(self.edits, e)} if e.nodes.keys() <= j.nodes.keys()):
            return self._carried_apart(e, r, before, when, found, frame)
        if (carried := self._carried(e, before, when)) is None:
            return found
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
        then = self._carried(e, before, when if e.returns else When(True, e.ends)).linear
        return add(add(middle[axis], away[axis]), self._reach(e, r, np.identity(3) if then is None else then, Q, middle))

    def _carried_apart(self, e, r, before, when, found, frame):
        """What `r`, which `e` found as `found`, is once earlier moves have taken the members of `e`'s object along each
        by a way of its own: with the member it is read of. A box is again the one they have at the end of `e` (as they are
        where `e` leaves no trace), about where their middle is."""
        axis = r.component - 12 if r.channel == "world" else r.component % 3
        if not _is_place(r) or axis == 3:
            return found

        def gone(r, component, when):
            return add(self._read(e, r, component), self._gone(e, r, before, when, frame)[axis])

        if not e._own_box(r) or not e.by_its_box(self.node):
            return gone(r, r.component, when)
        if e.returns:
            return gone(r, r.component, when)
        now, then = (_mid([[gone(b, axis + side, at) for b in self._boxes(e)] for side in (0, 3)]) for at in (
            when, When(True, e.ends)))
        return add(gone(r, r.component, When(True, e.ends)), less(now, then))

    def _gone(self, e, r, before, when, frame) -> list:
        """How far the member of `e`'s object that `r` is read of has been taken since `e` found it, in `frame`."""
        holds = [n for n in e.nodes.values() if any(m is r.node for m in _subtree(n))]
        if len(holds) == 1 and id(holds[0]) not in self.others:
            n, = holds
            self.others[id(n)] = self if n is self.node else Together(
                n, [j for j in self.edits if id(n) in j.nodes], self.of, self.clock)
        there = self.others[id(holds[0])] if len(holds) == 1 else None
        carried = None if there is None else there._carried(e, [j for j in before if id(there.node) in j.nodes], when)
        if there is None or carried.linear is not None:
            raise OverlapRefused(
                "MANIM_FORM_UNSUPPORTED", f"{_called(e.item)} moves an object as a whole while an earlier animation takes "
                "its members along each by a way of its own (one after another, or into a row) and they are turned or sized "
                "too: where the middle of the whole is meanwhile is known only as the film plays. Play them in a Sequential",
                *(e.item.site or (None, None))[:2])
        Q, _ = there._above(e, frame)
        return carried.away if Q is None else affine_vector(Q, carried.away, _ORIGIN)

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


def _mid(sides):
    """The middle between the least of the first of `sides` and the most of the second."""
    (low, *lows), (high, *highs) = sides
    for a, b in zip(lows, highs, strict=True):
        low, high = fold(X.minimum(low, a)), fold(X.maximum(high, b))
    return mul(add(low, high), .5)


def _property(r) -> str | None:
    return r.node.property_names()[r.property] if r.channel == "property" else None


def _seen(linear, Q):
    """A linear map of the coordinates that `Q` takes to others, in those."""
    if Q is None or all(_is(linear[i, j], 0.) for i in range(3) for j in range(3) if i != j) and _alike(
            linear[0, 0], linear[1, 1]) and _alike(linear[0, 0], linear[2, 2]):
        return linear
    return matmul3(matmul3(Q, linear), inverse(Q))


def _since(start, found, now, e) -> np.ndarray | None:
    """The linear map from one pose of a node to another, both made of `start`; None where neither its turn nor its size
    changed. `e` is the edit that found the first."""
    same = {p: all(a is b or not isinstance(a, X.Expr) and not isinstance(b, X.Expr) and a == b
                   for a, b in zip(found[p], now[p], strict=True)) for p in _LINEAR}
    if all(same.values()):
        return None
    if _flat(found):
        raise OverlapRefused(
            "MANIM_FORM_UNSUPPORTED", f"{_called(e.item)} starts on the frame where an earlier animation has its object "
            "flat (a flip is, halfway): nothing there says how large it is or which way it goes on. Start it a frame "
            "sooner or later, or play the two in a Sequential", *(e.item.site or (None, None))[:2])
    size = np.diag(np.array([1.] * 3 if same["scale"] else _apart_from("scale", start, found, now), dtype=object))
    even, lean = _alike(size[0, 0], size[1, 1]), leans(found["skew"]) or leans(now["skew"])
    all_even = even and _alike(size[0, 0], size[2, 2])
    if same["rotation"] and same["angle"] and same["skew"] and (all_even or not lean and _upright(found)):
        return size
    if same["rotation"] and same["skew"] and _upright(found, angle=False) and even and (all_even or not lean):
        return matmul3(_about_out(*_apart_from("angle", start, found, now)), size)
    if lean:
        return _settled(matmul3(matmul3(matmul3(_turn(now), lean_matrix(now["skew"])), size),
                                matmul3(_upright_again(found), _turn(found).T)), start)
    return matmul3(matmul3(_turn(now), size), _turn(found).T)


def _settled(M, start) -> np.ndarray:
    """`M`, in numbers where it is the same however the node stood at the start."""
    where = {id(e): (p, i) for p in _LINEAR for i, e in enumerate(start[p]) if isinstance(e, X.Expr)}
    if any(e.op in (X.Op.Param, X.Op.Read, X.Op.Time) and id(e) not in where
           for v in M.reshape(-1) if isinstance(v, X.Expr) for e in X.leaves(v)):
        return M

    def stood(seed):
        some = _Some(seed)
        turn = some("turn")

        def leaf(e):
            prop, i = where[id(e)]
            if prop == "rotation":  # any turn about OUT
                return (0., 0., math.sin(turn), math.cos(turn))[i]
            return some(e) if prop != "skew" or i == 0 else 0.

        return _numbers(M.reshape(-1), leaf)

    one, *others = map(stood, (1, 2, 3))
    if any(_apart(one, other).any() for other in others):
        return M
    return np.where(abs(one) < 1e-14, 0., one).reshape(3, 3).astype(object)


def _upright_again(pose) -> np.ndarray:
    """What takes the pose's lean back."""
    xy, xz, yz = pose["skew"]
    return np.array([[1., mul(-1., xy), less(mul(xy, yz), xz)], [0., 1., mul(-1., yz)], [0., 0., 1.]], dtype=object)


def _flat(pose) -> bool:
    """Whether it has its object flat, however large that is made."""
    return any(all(abs(_numbers((v,), _Some(seed).leaf)[0]) < 1e-9 for seed in range(3)) for v in pose["scale"])


def _ratio(a, b):
    """`a / b`, and 1 where `b` is 0: `a` is the same there, flat for a moment."""
    if a is b or not isinstance(b, X.Expr):
        return 1. if a is b else mul(a, 1. / b)
    return X.where(abs(b) > 0., a / X.where(abs(b) > 0., b, 1.), 1.)


def _apart_from(prop, start, found, now) -> list:
    """By how much a node is larger (`scale`) or turned further (`angle`) in one pose than in another. Where what it was
    at the start says nothing of that, it isn't in the answer."""
    where = {id(e): i for i, e in enumerate(start[prop]) if isinstance(e, X.Expr)}
    grows = prop == "scale"
    by = _ratio if grows else less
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
    """What says where a node stands, as the compile writes it, and the clips made of those that overlap."""

    def __init__(self):
        self.of = {}  # id(node) -> [_Written]
        self.nth = {}  # each edit's place in the order they were first written in
        self.instants = {}  # id(interval) -> those of the frame's instants it is one with: they move one node in no order
        self.trackers = []  # what `_Held` writes
        self.order = None  # which of two the script puts first, made when it is asked
        self.made = False

    def record(self, compiler, c, interval, clip, fn, alone=None) -> None:
        """An edit `fn` of a place, a turn or a size: written as `clip`, or else (`alone` says how) by itself."""
        w = _Written(compiler.current, c, interval, clip, fn, alone, 0)
        self.of.setdefault(id(c.node), []).append(w._replace(nth=self.nth.setdefault(w.edit(), len(self.nth))))

    def in_order(self) -> None:
        """Puts what was written of an edit later on, at length, with the rest of it."""
        for written in self.of.values():
            written.sort(key=lambda w: w.nth)

    def as_one(self, compiler, node, prop, records) -> list:
        """The `records` of the clips on `node`'s `prop`, as `Properties.as_one`: what is called off, or is the way in of what
        is still there, leaves nothing that is known before `make_one`."""
        if self.made or not records or not (returns := compiler.returns).later:
            return records
        off = {id(r) for r in records if returns.finds(r[1][0], node) or returns.of(r[1][0], node) is not None}
        return [(*r[:2], None, None) if id(r) in off else r for r in records]

    def make_one(self, compiler) -> None:
        """Writes the moves of each node that overlap as one clip of each property."""
        self.made = True
        known = {}

        def in_turn(a, b) -> bool:
            key = id(a), id(b)
            if key not in known:
                known[key] = a is not b and compiler.before(a, b)
            return known[key]

        def all_in_turn(written) -> bool:  # where each is before the next
            return all(a.edit() == b.edit() or in_turn(a.item, b.item) for a, b in zip(written, written[1:]))

        crossed = {i: written[0].change.node for i, written in self.of.items() if not all_in_turn(written)}
        returns = compiler.returns
        for i, written in self.of.items() if returns.later else ():
            node = written[0].change.node
            if any(returns.finds(x, node) or returns.of(x, node) is not None for w in written for x in w.change.by or (w.item,)):
                crossed[i] = node
        if not crossed and all(all_in_turn(sorted(self.of[i] + self.of[j], key=lambda w: w.nth)) for i in self.of
                               for j in _above(self.of[i][0].change.node) if j in self.of):
            return
        edits, timed = self._edits(compiler)
        passing = self._passing(edits) if timed else {}
        for e in edits:
            for nid, of in passing.get(id(e), {}).items():
                if x := next((x for x in (e, *of) if x.alone), None):
                    self._refuse_alone(compiler, x, next(j for j in of if j.returns) if x is e else e, *next(iter(x.alone)))
        crossed.update({i: n for e in edits if id(e) in passing for i, n in e.nodes.items()})
        held, spans, posed = {}, {}, _Posed(compiler)
        for nid, node in crossed.items():
            mine = [e for e in edits if nid in e.nodes]
            self._check_alone(compiler, node, mine, in_turn, timed)
            if not timed:
                continue  # nothing says when they play, and the engine judges them
            runs = _runs(mine, in_turn)
            for k, run in enumerate(runs):
                if any(_meet(a, b) or id(a) in passing for i, a in enumerate(run) for b in run[:i] or [a]) or any(
                        nid in e.back or nid in e.until or any(n == nid for n, _ in e.left_out) for e in run):
                    self._write(compiler, node, run, held, spans, posed, passing, [e for later in runs[k + 1:] for e in later])
        for inputs in held.values():
            inputs.write()
            self.trackers += [t for t, _ in inputs.reads[::2]]

    def _edits(self, compiler) -> tuple:
        """What every animation does to where its nodes stand, and whether something says when each plays."""
        listed = {id(x): i for i, x in enumerate(compiler.items)}
        solved, returns = compiler._frames(need=False), compiler.returns
        found, frames, leaving = {}, {}, []
        for w in (w for written in self.of.values() for w in written):
            c, key = w.change, w.edit()
            if key not in found:
                if id(w.interval) not in frames:
                    frames[id(w.interval)] = _frames(compiler, w.item, w.interval, solved)
                by = c.by or (w.item,)
                found[key] = Edit(w.item, w.interval, *(frames[id(w.interval)] or (0, 1)), by=by, window=c.window,
                                  index=min(listed.get(id(x), len(listed)) for x in by))
            by, fn = found[key].by[0], w.fn
            if returns.finds(by, c.node) and ends_as_it_starts(c):
                found[key].nodes[id(c.node)] = c.node
                found[key].left_out.add((id(c.node), c.prop))
                continue
            if (later := returns.of(by, c.node)) is not None:  # it isn't taken off, so it isn't put back as it was
                leaving.append((found[key], c.node, later))
                fn = lambda p, *cur, c=c: tuple(c.value(p, cur))  # noqa: E731
            found[key].takes(c.node, c.prop, fn, adds=c.adds, alone=w.alone)
            if c.stops is not None:
                found[key].stops[id(c.node)] = c.stops
        for e, node, later in leaving:
            its = next((x for x in found.values() if x.by[0] is later), None)
            if its is None:
                when = returns.when(later)
                found[later] = its = Edit(later, compiler._timed(later), when.first, when.last, window=when.window,
                                          index=compiler.listed(later))
            its.nodes[id(node)], e.then[id(node)] = node, its
            if getattr(later, "remover", False):
                e.until[id(node)] = its.last
            else:
                e.back[id(node)] = its
        return [*found.values()], None not in frames.values()

    @staticmethod
    def _passing(edits) -> dict:
        """The accents and entrances that have a part of a move's object elsewhere, or larger, for a moment as the move
        reads its box: `{id(edit): {id(the node read of, or drawn in that): [what moves that node, by where it starts]}}`."""
        out, on = {}, []
        for e in sorted(edits, key=lambda e: e.first):
            on = [x for x in on if x.over > e.first]
            for x in on:
                if not (x.begins < e.first < (x.over if x.back or x.until else x.ends) and x.own & e.own) or x.nodes.keys() >= e.nodes.keys() or not x.returns:
                    continue
                for n in {id(m): m for of in e.nodes.values() for r in e.reads(of)
                          for m in (_subtree(r.node) if e._own_box(r) else [r.node]) if id(m) in x.nodes}.values():
                    out.setdefault(id(e), {})[id(n)] = [*_earlier([j for j in edits if id(n) in j.nodes], e)]
            on.append(e)
        return out

    def _check_alone(self, compiler, node, edits, in_turn, timed) -> None:
        """Refuses an edit that stands alone (of what follows a value, or one that is undone at its end) beside another
        that changes what it does, or that goes by it."""
        nid = id(node)
        alone = [e for e in edits if any(n == nid for n, _ in e.alone)]
        for e in alone:
            for x in edits:
                if x is e or in_turn(x.item, e.item) or in_turn(e.item, x.item) or timed and not _meet(x, e):
                    continue
                mine = [p for n, p in e.alone if n == nid]
                if x.returns and not e.returns and timed and x.first >= e.first:  # it rides on what `e` makes, by a clip
                    mine = [p for p in mine if x.alone.get((nid, p)) == "MAP"]
                undone = not e.returns and any(e.alone.get((nid, p)) in _UNDONE for p in e.changes(node))
                for one, other, prop in (*((e, x, p) for p in mine), *(
                        (x, e, p) for n, p in x.values if undone and n == nid)):
                    if not one.free_of(other, node, prop) or all(j.alone.get((nid, prop)) in _UNDONE for j in (e, x)):
                        what = prop if (nid, prop) in e.alone else mine[0] if mine else prop
                        self._refuse_alone(compiler, e, x, nid, what)

    @staticmethod
    def _refuse_alone(compiler, e, x, nid, prop) -> None:
        from .compile import _written

        raise DiagnosticError(
            "PROPERTY_CONFLICT", f"{_written(e.item)} and {_written(x.item)} move {_named(e.nodes[nid])} at once, and its {prop} "
            "follows a value: what the one does depends there on what the other has done, which nothing takes into account. "
            f"{compiler.put_in_order(x.item, e.item)}", *e.item.site[:2])

    def _write(self, compiler, node, run, held, spans, posed, passing, after) -> None:
        first, last = min(e.first for e in run), max(e.last for e in run)
        seen = {}

        def over(e):
            if id(e.interval) not in held:
                held[id(e.interval)] = _Held(compiler, e.interval, e.item.site, e.nodes.values())
            return held[id(e.interval)]

        def capture(e, x, leaf=None):
            """A leaf of `e`'s template, as `e` found it."""
            leaf = leaf or at_start
            if x.op == X.Op.Read and x.owner.captured and id(getattr(x.owner, "node", None)) in passing.get(id(e), ()):
                return lasting(e, x.owner, leaf)
            return leaf(e, x)

        def at_start(e, x):
            if x.op not in (X.Op.Read, X.Op.Time) or (e.first, e.last) == (first, last) or (
                    e.first == first and x.op == X.Op.Read and x.owner.captured):
                return calm(e, x)
            return over(e).read(calm(e, x))

        def kept(e, x):
            return over(e).read(calm(e, x)) if x.op in (X.Op.Read, X.Op.Time) else x

        def calm(e, x):
            """The read `x`, of a box that parts of are elsewhere for a moment as `e` starts: of a copy without that."""
            r = x.owner if x.op == X.Op.Read and id(e) in passing else None
            return x if r is None or r.channel in ("property", "world") else X.read(calmed(e, r))

        def calmed(e, r):
            parts = [m for m in [*_subtree(r.node)][1:] if id(m) in passing.get(id(e), ())]
            if not parts:
                return r
            if (key := (id(e), id(r.node))) not in seen:
                seen[key] = posed.copy_with(e, r.node, {id(m): one.pose(before, When(True, e.first)) for m in parts
                                                        for one, _, before in [without(e, m, kept)]})
            copy, within = seen[key]
            return replace(r, node=copy, frame=within.get(id(r.frame), r.frame))

        def without(e, n, leaf):
            """Of `n`, a node that an accent or an entrance of a part of `e`'s object has elsewhere as `e` starts: what has
            moved it, with an edit that stands for what `e` reads of it, and those that have not to do with that."""
            key = id(e), id(n), leaf
            if key not in seen:
                alone = Edit(e.item, e.interval, e.first, e.last, window=(0, 0))
                alone.takes(n, "translation", lambda p, *_: tuple(n.read_box("anchor", i, captured=True) for i in range(3)))
                since = _runs(passing[id(e)][id(n)], lambda a, b: False)[-1]
                one = Together(n, [*since, alone], SimpleNamespace(
                    start=lambda n, prop: start(n, prop, since, over(since[0]).read), begun=None,
                    capture=lambda j, x: leaf(e, x) if j is alone else capture(j, x, kept),
                    place=lambda j, n: place(*((e, n, leaf) if j is alone else (j, n, partial(capture, leaf=kept)))),
                    box=lambda j, r, linear: box(e, r, linear, leaf, True) if j is alone else box(j, r, linear, kept)))
                seen[key] = one, alone, tuple(j for j in one.edits if j is not alone and (
                    not j.returns or j.nodes.keys() >= e.nodes.keys()))
            return seen[key]

        def lasting(e, r, leaf):
            """What `r` would be as `e` finds it without the accents and the entrances of a part of its object."""
            one, alone, before = without(e, r.node, leaf)
            if (name := _property(r)) in _PLACE:
                return one.pose(before, When(True, e.first))[name][r.component]
            return one._carried_read(alone, r, before, When(True, e.first))

        def box(e, r, linear, leaf=at_start, as_it_is=False):
            """The box that `r` tells of with `linear` made on its node, about where that is."""
            n = r.node
            if as_it_is or id(n) not in passing.get(id(e), ()):
                return leaf(e, posed.box(e, calmed(e, r), linear))
            one, alone, before = without(e, n, leaf)
            back = one._carried(alone, before, When(True, e.first)).linear
            away = [less(a, b) for a, b in zip(place(e, n, partial(capture, leaf=leaf)), place(e, n, leaf), strict=True)]
            if (Q := one._above(alone, None)[0]) is not None:
                away = affine_vector(Q, away, _ORIGIN)
            return add(leaf(e, posed.box(e, calmed(e, r), linear if back is None else matmul3(linear, back))), away[r.component % 3])

        def clips(node, prop, run=run):
            return [w.clip for w in self.of.get(id(node), ()) if w.change.prop == prop and w.alone is None and any(
                w.interval is e.interval for e in run)]

        def start(node, prop, run=(*run, *after), read=lambda x: x):
            mine = {*map(id, clips(node, prop, run))}
            base = _components(node.base(prop))
            if not any(isinstance(v, X.Expr) for v in base) and all(id(c) in mine for c in node.clips(prop)):
                return tuple(map(float, base))  # nothing else has moved it
            return tuple(read(node.read(prop, i, captured=True)) for i in range(len(base)))

        def place(e, n, capture=capture):
            if isinstance(n, Glyph) or isinstance(n.parent, _Container):
                return [capture(e, n.read_world(12 + i, captured=True, frame=n.parent)) for i in range(3)]
            return [capture(e, n.read("translation", i, captured=True)) for i in range(3)]

        for frame in sorted({e.first for e in run if e.instant}):
            self._at_once(compiler, [e for e in run if e.instant and e.first == frame])
        # What starts amid the others has begun where its own clock holds: a clip that starts then finds it not yet begun.
        made = Together(node, run, SimpleNamespace(
            start=start, capture=capture, place=place, box=box,
            begun=lambda e: over(e).read(_ONE) > 0.), (first, last))
        final = made.pose()
        for e, prop in ((e, prop) for e in run for i, prop in e.alone if i == id(node) and i in e.then):
            self._called_off(compiler, node, e, prop, spans)
        for prop in _PLACE:
            mine = [e for e in made.edits if (id(node), prop) in e.values.keys() - e.alone.keys()]
            self._leave_out(compiler, node, prop, run)
            if not mine or len(mine) == 1 and id(mine[0]) not in made.stops and id(mine[0]) not in passing and not mine[
                    0].until and all(
                    a is b for a, b in zip(final[prop], made._applied(mine[0], (), made.found, NOW)[prop], strict=True)):
                continue  # one move alone says what it is, by its own clip
            during = next((e.interval for e in run if (e.first, e.last) == (first, last)), None)
            if during is None:
                key = tuple(sorted({id(e.interval) for e in run}))
                if key not in spans:
                    spans[key] = compiler._span([(e.item, e.interval) for e in sorted(run, key=lambda e: e.first)],
                                                compiler._frames(need=False))
                    compiler.stand_for(spans[key], max(run, key=lambda e: e.last).item)
                during = spans[key]
            here = {id(e): i for i, e in enumerate(made.found[prop]) if isinstance(e, X.Expr)}
            for clip in clips(node, prop):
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

    def _called_off(self, compiler, node, e, prop, spans) -> None:
        """Writes anew what `e`, which took `node` away until something else came first (`Edit.then`), does to a `prop` that
        follows a value: it rides on that value, and is gone when the other is over."""
        its, (w,) = e.then[id(node)], [w for w in self.of[id(node)] if w.change.prop == prop and (
            w.item, w.interval, w.change.by or (w.item,), w.change.window) == (e.item, e.interval, e.by, e.window)]
        if w.alone != "MAP" and w.clip is None or prop == "rotation":
            self._refuse_alone(compiler, e, its, id(node), prop)
        if (key := tuple(sorted({id(e.interval), id(its.interval)}))) not in spans:  # as `_write` has it
            spans[key] = compiler._span([(x.item, x.interval) for x in (e, its)], compiler._frames(need=False))
            compiler.stand_for(spans[key], its.item)
        none = SimpleNamespace(capture=None, box=None, place=None, start=lambda n, p: ())
        progress = Together(node, [e], none, (e.first, max(e.last, its.last)))._progress(e, NOW)

        def now(p, cur):
            along, = X.replace_leaves((progress,), lambda x: p if x.op == X.Op.Param else None)
            return e.values[id(node), prop](along, *cur)

        maps = compiler.maps
        if w.alone == "MAP":
            maps.over(w.change, w.interval, spans[key], now)
            return
        delta = None

        def fn(p, *cur):
            nonlocal delta
            delta = tuple(v - x for v, x in zip(now(p, cur), cur, strict=True))
            return tuple(b + d for b, d in zip(_components(node.base(prop)), delta, strict=True))

        node.drop_clip(w.clip)
        clip = compiler._exprs(node.progress(prop, fn, during=spans[key], release=True, site=e.item.site))
        if prop == "translation":  # `fn` leaves delta where it is traced
            maps.offsets[:] = [o for o in maps.offsets if o[1] is not w.clip] + [(node, clip, clip.expr and delta)]

    def _leave_out(self, compiler, node, prop, run) -> None:
        """Takes off the clips by which an entrance would come in from where its object isn't."""
        without = {(id(e.item), e.by) for e in run if (id(node), prop) in e.left_out}
        if not without:
            return
        for w in self.of[id(node)]:
            if w.change.prop == prop and (id(w.item), w.change.by or (w.item,)) in without:
                if w.clip is not None:
                    node.drop_clip(w.clip)
                elif w.alone == "MAP":
                    compiler.maps.leave_out(w.change, w.interval)
                    compiler.bound[id(node), prop] -= 1
        records = compiler.written[id(node), prop]
        compiler.written[id(node), prop] = [r for r in records if (id(r[0]), r[1]) not in without]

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


class _Written(namedtuple("_Written", "item change interval clip fn alone nth")):
    """An edit of one property of a node, as an animation writes it."""

    def edit(self) -> tuple:
        """What it is a part of: all that one animation does."""
        return id(self.item), id(self.interval), tuple(map(id, self.change.by or (self.item,))), self.change.window


def _above(node):
    """The ids of the nodes that `node` is drawn inside."""
    while (node := node.parent) is not None:
        yield id(node)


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


def _runs(edits, in_turn) -> list:
    """The moves of one node in groups with no moment between them in which none goes on."""
    out = []
    for e in sorted(edits, key=lambda e: (e.first, e.last, e.index)):
        if out and any(x.over > e.first or _meet(x, e) and not in_turn(x.item, e.item) for x in out[-1]):
            out[-1].append(e)
        else:
            out.append([e])
    return out


class _Held:
    """What moves that start after the first ones, or end before the last, read: taken over their own interval, and
    held from its end. `moves`: the nodes they move."""

    def __init__(self, compiler, interval, site, moves=()):
        self.compiler, self.interval, self.site, self.moves = compiler, interval, site, tuple(moves)
        self.reads, self.of = [], {}

    def read(self, x):
        if id(x) not in self.of:
            i = len(self.reads)
            if i % 2 == 0:
                self.tracker = Tracker()
                self.tracker.site = self.site
                self.tracker._moves = self.moves  # how they stand is what it holds, and follows nothing (`Lens.check_live`)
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
        self.compiler, self.made, self.until = compiler, {}, {}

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
            whole = letter and self.made.get((id(top), turn, "letters")) or self._copy(e, top)[0]
            if letter:
                self.made[id(top), turn, "letters"] = whole
            copy = whole.children[next(i for i, n in enumerate(top.children) if n is node)] if letter else whole
            edit_live(copy, linear, _components(copy.base("translation")))
            self.made[id(node), turn] = copy
        copy = self.made[id(node), turn]
        self._read_by(e, copy)
        return X.read(replace(r, node=copy))

    def _read_by(self, e, copy) -> None:
        """`e` finds `copy` as it starts, and what only it and those before it read may go with what they move."""
        while copy.parent is not self.compiler.core.root:
            copy = copy.parent
        if self.until.get(id(copy), -1) < e.last:
            self.until[id(copy)] = e.last
            self.compiler.__dict__.setdefault("_kept_for", {}).update((id(n), e.item) for n in _subtree(copy))

    def copy_with(self, e, node, poses) -> tuple:
        """`_copy`, with those of its nodes that are in `poses` by id as that says."""
        copy, within = self._copy(e, node)
        for old, new in zip(_subtree(node), _subtree(copy), strict=True):
            for prop, value in poses.get(id(old), {}).items():
                setattr(new, prop, value if len(value) > 1 else value[0])
        return copy, within

    def _copy(self, e, node) -> tuple:
        """A copy of `node`, in groups that stand as what holds it does, and those by the ids of what they stand for."""
        root = self.compiler.core.root
        copy = out = node.copy(keep_clip=lambda c: c.prop is not Node.visible and c.prop.name not in _PLACE)
        for old, new in zip(_subtree(node), _subtree(copy), strict=True):
            self._pose_as(new, old)
        above, within = node.parent, {}
        while above is not None and above is not root:
            held = within[id(above)] = Group()
            self._pose_as(held, above)
            out, above = held.add(out), above.parent
        out.visible = False
        root.add(out)
        self._read_by(e, copy)
        return copy, within

    @staticmethod
    def _pose_as(new, old) -> None:
        for prop in _PLACE:
            value = _components(old.base(prop))
            if prop == "translation" and isinstance(old.parent, _Container):  # from where that lays it out
                value = tuple(old.read_world(12 + i, frame=old.parent) for i in range(3))
            elif old.clips(prop) or any(isinstance(v, X.Expr) for v in value):
                value = tuple(old.read(prop, i) for i in range(len(value)))
            setattr(new, prop, value if len(value) > 1 else value[0])
