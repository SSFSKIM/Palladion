"""Move a binding, not a sample of it.

A clip holds numbers. Put its clock and inputs (including start captures)
on trackers, so what holds is the map. Its argument stays in the node's
base expression. Every reader then sees the same pose.

A move is a function of the pose it finds, and that pose stays live. Two rules say what else is:

- An object's own place is live. Its box, read where the move starts, travels with it. So a scale
  about its centre leaves the centre on its driver, and a placement (`move_to`, `set_x`, `next_to`,
  a line's ends) cancels the driver on the axes it sets, where it stands in the chain. A group has a place where it was the
  group that something was said to place (`g.always.set_x(v)`, written in each member): that is said of the scene, however the
  group is turned or sized since. Another collection has none: its box and its pivot are the ones the move found.
  Where a value turns or sizes it, its place is where its middle is (`_middle`), which its node's
  translation alone does not say: the middle travels, and the turn goes on about it. What says how
  large it is to be (`set_width`, a line's ends) cancels the driver of its size, as a placement does.
- A coordinate that something else in the same move already moves is not moved again.

Both are asked of the expressions, on numbers (`Move._kinds`, `_Moved`), not of the names called.
"""

from __future__ import annotations

import itertools
import math
import random
from dataclasses import dataclass, replace
from functools import cmp_to_key, partial, reduce
from types import SimpleNamespace

import numpy as np

from palladion import expr as X
from palladion.core.properties import LINEAR, PLACING, UNPLACED, linear_part
from palladion.core import nodes as N
from palladion.core.nodes import Node, Tracker
from palladion.mobject.together import LED
from palladion.ir.diagnostics import DiagnosticError

from .composition import _called, _is_live, _reads_live
from .presence import _read_targets, _subtree
from .view import carry_marks

_SUMS = {X.Op.Add, X.Op.Sub, X.Op.Mul, X.Op.Div, X.Op.Neg}
_ENDS = {X.Op.Min, X.Op.Max}
_READ = _SUMS | _ENDS  # what `_Sum` reads the sides of
_CLOCK = (.08, .3, .5, .7, .92, 1.)  # where a move is tried: the members of a lagged one start apart


class MoveRefused(DiagnosticError, NotImplementedError):
    """What a move of a live place cannot do (MANIM_FORM_UNSUPPORTED), at the author's line."""


def maps(writer, prop):
    return prop in writer._mapped_props and (writer.suspend_mobject_updating or writer._takes_over)


def _components(value) -> tuple:
    return tuple(value) if isinstance(value, tuple) else (value,)


# -- expressions tried on numbers -------------------------------------------------------------
def _numbers(exprs, leaf) -> np.ndarray:
    """`exprs` where each input `e` (a parameter, a read, the time) is `leaf(e)`."""
    return _Numbers(leaf)(exprs)


class _Numbers:
    """`_numbers` of one `leaf`, asked again and again: what expressions share is worked out once. `fixed(id)`, if given,
    is the number of all that no parameter has a part in, whatever that is: a group's box."""

    def __init__(self, leaf, fixed=None):
        self.leaf, self.fixed, self.run, self.seen, self.held = leaf, fixed, X._Eval(), set(), []

    def __call__(self, exprs) -> np.ndarray:
        exprs = [X.lift(e) for e in exprs]
        self.held.append(exprs)  # by id, so each is to live as long as this
        stack = [(e, False) for e in reversed(exprs)]
        with np.errstate(all="ignore"):
            while stack:
                e, ready = stack.pop()
                if ready:
                    if not e.has_loop and e.op != X.Op.Loop:  # (those are worked out as their results are asked)
                        self.run.value(e, None)  # what it is made of first: a group's box is as deep as the group is large
                    continue
                if id(e) in self.seen:
                    continue
                self.seen.add(id(e))
                if e.op in (X.Op.Param, X.Op.Read, X.Op.Time):
                    self.run.memo[id(e)] = np.float64(self.leaf(e))
                elif self.fixed is not None and e.args and not (e.has_param or e.has_loop) and e.type == X.Type.F64:
                    self.run.memo[id(e)] = np.float64(self.fixed(id(e)))
                elif e.args:
                    stack.append((e, True))
                    stack.extend((a, False) for a in reversed(e.args))
            return np.array([float(self.run.value(e, None)) for e in exprs])


class _Tries:
    """`_numbers` for many cases at once: `leaf(e)` is an input's numbers, one for each case. Asked again and again: what
    expressions share is worked out once."""

    def __init__(self, leaf):
        self.leaf, self.known, self.held = leaf, {}, []

    def __call__(self, exprs) -> list:
        """What each of `exprs` comes to in each case."""
        exprs, known = [X.lift(e) for e in exprs], self.known
        self.held.append(exprs)  # by id, so each is to live as long as this
        stack = [(e, False) for e in reversed(exprs)]
        with np.errstate(all="ignore"):
            while stack:
                e, ready = stack.pop()
                if id(e) in known:
                    continue
                if e.op == X.Op.Const:
                    known[id(e)] = float(e.value)
                elif not e.args:
                    known[id(e)] = np.array(self.leaf(e), dtype=float)
                elif e.op == X.Op.LoopResult:
                    known[id(e)] = self._each(e, [x for x in X.leaves(e) if x.op in (X.Op.Param, X.Op.Read, X.Op.Time)])
                elif ready:
                    known[id(e)] = self._of(e, [known[id(a)] for a in e.args])
                else:
                    stack.append((e, True))
                    stack.extend((a, False) for a in reversed(e.args) if id(a) not in known)
        return [known[id(e)] for e in exprs]

    def _of(self, e, args):
        if (at_once := _AT_ONCE.get(e.op)) is not None:
            return at_once(*args)
        try:
            rule = X._EVAL[e.op]
        except KeyError:  # it goes by more than its arguments
            return self._each(e, e.args)
        return np.array([float(rule(*vs)) for vs in np.atleast_2d(np.array(np.broadcast_arrays(*args)).T).reshape(-1, len(args))])

    def _each(self, e, by):
        """`e` for one case after another, from what `by`, of what it is made of, comes to in each."""
        its = np.array(np.broadcast_arrays(*self(by))).reshape(len(by), -1) if by else np.zeros((0, 1))
        return np.array([float(X.replace_leaves((e,), lambda x: None, {id(x): X.lift(float(v)) for x, v in zip(by, vs, strict=True)})[0])
                         for vs in its.T])


_AT_ONCE = {X.Op.Add: np.add, X.Op.Sub: np.subtract, X.Op.Mul: np.multiply, X.Op.Div: np.true_divide, X.Op.Neg: np.negative,
            X.Op.Min: np.minimum, X.Op.Max: np.maximum, X.Op.Sqrt: np.sqrt, X.Op.Abs: np.fabs,
            X.Op.Select: lambda c, a, b: np.where(np.not_equal(c, 0.), a, b)}


def _apart(a, b) -> np.ndarray:
    """Where two results differ beyond rounding: `np.isclose` within 1e-7, its NaN equal, written out as this is asked of each
    member of a group."""
    a, b = np.asarray(a, dtype=float), np.asarray(b, dtype=float)
    with np.errstate(all="ignore"):
        return ~(np.isfinite(b) & (np.abs(a - b) <= 1e-7 + 1e-7 * np.abs(b)) | (a == b) | (a != a) & (b != b))


class _Some:
    """An arbitrary number for each thing asked about, the same each time."""

    def __init__(self, seed: int):
        self.rng, self.held, self.asked = np.random.default_rng(seed), {}, 0  # (how often it was)

    def __call__(self, key) -> float:
        self.asked += 1
        if key not in self.held:
            self.held[key] = float(self.rng.uniform(.5, 2.))
        return self.held[key]

    def leaf(self, e) -> float:
        return self(e.owner._key() if e.op == X.Op.Read else (e.op, e.index))


# -- what the same move already moves ------------------------------------------------------------
class _Sum:
    """What is left of a value, from how it is written: a placement cancels the driver, and a quarter turn leaves 6e-17
    of it, which is rounding. An expression is a sum of products here, and what both sides of a least or a greatest have in
    them is outside it: a box goes as far as all it is over. What is no sum, product or number is one thing
    with a share, whatever numbers it comes to: a value held at 0 or below still follows that value."""

    ROUNDING, TERMS = 1e-14, 64

    def __init__(self):
        self.of, self.things = {}, []  # id(e) -> (e, {what is multiplied, as places in `things`: its share}), a number at ()
        self.at = {}  # id(e) -> the place in `things` of the one thing `e` is

    def left(self, v):
        """`v`, or what it comes to once nothing live has a share in it."""
        if not isinstance(v, X.Expr):
            return v
        terms = self._terms(v)
        if _reads_live([self.things[i] for k in terms for i in k]):
            return v
        return self._value(terms, v)

    def _value(self, terms, e):
        """`terms`, those of `e` or of a part of it, as a value. What is multiplied is so in the order it has in `e`, whatever was
        asked before."""
        met = self._met(e) if any(len(k) > 1 for k in terms) else {}
        return sum((math.prod((self.things[i] for i in (k if len(k) < 2 else sorted(k, key=met.get))), start=share)
                    for k, share in terms.items()), 0.)

    def _met(self, e) -> dict:
        """The things of `e`, by their places in `things`, each with its turn as `_terms` comes to them."""
        out, seen, stack = {}, set(), [e]
        while stack:
            if id(x := stack[-1]) in seen:
                stack.pop()
            elif todo := [a for a in ([x.args[1 if bool(x.args[0]) else 2]] if x.op == X.Op.Select and id(x) not in self.at
                                      else x.args if x.op in _READ else ()) if id(a) not in seen]:
                stack.extend(todo)
            else:
                seen.add(id(x))
                if id(x) in self.at:
                    out[self.at[id(x)]] = len(out)
        return out

    def _terms(self, e) -> dict:
        stack = [e]
        while stack:
            if id(x := stack[-1]) in self.of:
                stack.pop()
            elif x.op == X.Op.Select and not ((asked := x.args[0]).has_time or asked.has_param or asked.has_loop):  # no choice is left
                if id(goes := x.args[1 if bool(asked) else 2]) in self.of:
                    self.of[id(x)] = x, self.of[id(goes)][1]
                else:
                    stack.append(goes)
            elif x.op in _READ and (todo := [a for a in x.args if id(a) not in self.of]):
                stack.extend(todo)
            else:
                terms = {(): float(x)} if not (x.has_time or x.has_param or x.has_loop) else self._written(x)
                if terms is None:
                    terms = {(len(self.things),): 1.}
                    self.at[id(x)] = len(self.things)
                    self.things.append(x)
                self.of[id(x)] = x, {k: v for k, v in terms.items() if not k or not abs(v) < self.ROUNDING}
        return self.of[id(e)][1]

    def _written(self, e) -> dict | None:
        """`e` in the terms of its operands; None where it is one thing."""
        if e.op not in _READ:
            return None
        a, b = (self.of[id(x)][1] for x in (e.args[0], e.args[-1]))
        out = {}
        if e.op in _ENDS:
            both = {k: v for k, v in a.items() if k and abs(v - b.get(k, 0.)) <= 100 * self.ROUNDING * abs(v)}
            rests = [{k: v for k, v in x.items() if k not in both} for x in (a, b)]
            if all(x.keys() <= {()} for x in rests):
                return {**both, (): float((min if e.op == X.Op.Min else max)(x.get((), 0.) for x in rests))}
            if not both:
                return None
            self.at[id(e)] = len(self.things)
            self.things.append((X.minimum if e.op == X.Op.Min else X.maximum)(*(self._value(x, e) for x in rests)))
            return {**both, (len(self.things) - 1,): 1.}
        if e.op == X.Op.Neg:
            return {k: -v for k, v in a.items()}
        if e.op == X.Op.Div:
            return {k: v / b[()] for k, v in a.items()} if b.keys() == {()} and b[()] else None
        if e.op == X.Op.Mul and len(a) * len(b) <= self.TERMS:
            for (k, v), (m, w) in itertools.product(a.items(), b.items()):
                key = tuple(sorted(k + m))
                out[key] = out.get(key, 0.) + v * w
            return out
        if e.op in (X.Op.Add, X.Op.Sub) and len(a) + len(b) <= self.TERMS:
            for k in {**a, **b}:
                v, w = a.get(k, 0.), b.get(k, 0.) * (1. if e.op == X.Op.Add else -1.)
                out[k] = v + w if not k or abs(v + w) > 100 * self.ROUNDING * abs(v) else 0.
            return out


class _Moved:
    """What live reads give before and after the nodes of one move are put elsewhere, each moved
    component by an amount of its own. The poses are arbitrary, so a value that is the same before
    and after does not come from the move."""

    def __init__(self, moves, base, clocks, seed):
        self.moves, self.base, self.clocks = moves, base, clocks
        self.some = _Some(seed)
        self.props, self.worlds, self.shapes, self.boxes = {}, {}, {}, {}

    def both(self, exprs, but=None) -> tuple:
        """`exprs` before and after. A read of the node `but` itself stays as it was."""
        got = {}

        def value(e, k):
            if e.op != X.Op.Read or e.owner.captured:
                return self.some.leaf(e)
            if id(e) not in got:
                a, b = self.read(e.owner)
                got[id(e)] = (a, a if e.owner.node is but else b)
            return got[id(e)][k]

        return _numbers(exprs, lambda e: value(e, 0)), _numbers(exprs, lambda e: value(e, 1))

    def read(self, r) -> tuple:
        if r.channel == "property":
            pair, i = self.prop(r.node, r.node.property_names()[r.property]), r.component
        elif r.channel == "world":
            pair, i = [m.T.ravel() for m in self.world(r.node, r.frame)], r.component
        else:
            pair, i = self.box(r), r.component
        return pair[0][i], pair[1][i]

    def prop(self, node, name) -> tuple:
        key = id(node), name
        if key in self.props:
            return self.props[key]
        base = _components(self.base(node, name))
        some = np.array([self.some((key, i)) for i in range(len(base))])
        self.props[key] = some, some  # a cycle tells nothing
        a, b = self.found(node, name, base, some)
        self.props[key] = a, self.moved(node, name, a, b)
        return self.props[key]

    def found(self, node, name, base, some) -> tuple:
        """What `node`'s `name` is before and after by what it reads alone."""
        if any(isinstance(v, N.FromCurrent) for v in base):
            return some, some
        a, b = self.both(base)
        if node.clips(name) and id(node) not in self.clocks:  # at any time, not only as authored
            return a + some, b + some
        return a, b

    def moved(self, node, name, a, b) -> np.ndarray:
        """`b`, what `node`'s `name` is once what it reads has moved, moved itself; `a` is what it was."""
        change = self.moves.get(id(node), (None, {}))[1].get(name)
        if change is None:
            return b
        cur = tuple(X.param(i + 1) for i in range(len(b)))
        out = change.value(X.param(), cur)
        return b + [0. if v is x else self.some(("moved", (id(node), name), i)) for i, (v, x) in enumerate(zip(out, cur))]

    def world(self, node, frame) -> tuple:
        if node is None or node is frame:
            return np.identity(4), np.identity(4)
        key = id(node), id(frame)
        if key not in self.worlds:
            slot = 0.
            if isinstance(node.parent, N._Container):
                slot = [self.some((id(node), "slot", i)) for i in range(3)]
            out = []
            for k, above in enumerate(self.world(node.parent, frame)):
                t, q, a, *rest = (self.prop(node, p)[k] for p in PLACING)
                m = np.identity(4)
                m[:3, :3], m[:3, 3] = linear_part(q, a[0], *rest), t + slot
                out.append(above @ m)
            self.worlds[key] = tuple(out)
        return self.worlds[key]

    def outline(self, node) -> tuple | None:
        """Points of the outline of `node`, one of expressions, before and after, in its own coordinates."""
        exprs = _outline_of(node)
        if not any(isinstance(e, X.Expr) for e in exprs):
            return None
        out = []
        for v in self.both(exprs, but=node):
            if isinstance(node, N.LinearPath):
                at = np.cumsum([0, *(len(values) for _, values in node.terms)])
                v = sum(np.asarray(m) @ v[i:j].reshape(-1, 2) for (m, _), i, j in zip(node.terms, at, at[1:]))
            v = v.reshape(-1, v.size if isinstance(node, N.ParametricCurve) else 2)
            out.append(np.pad(v, ((0, 0), (0, 3 - v.shape[1]))))
        return tuple(out)

    def shape(self, node, anchors=False):
        """The points that bound what `node` itself draws, in its own coordinates: a path's own where they are numbers
        (`anchors`: those its verbs end on). None where it draws nothing."""
        if isinstance(node, (N.Group, N._Container, Tracker)) or (isinstance(node, N.Path) and not len(node.points)):
            return None
        key = id(node), anchors
        if key not in self.shapes:
            def corners(what):
                two = [[self.some((id(node), what, k, i)) for i in range(3)] for k in range(2)]
                return np.array([[two[i >> j & 1][j] for j in range(3)] for i in range(8)])

            bounds = None if getattr(node, "drawings", ()) else _bounds(node, anchors)
            a = b = corners("drawn") if bounds is None else bounds
            self.shapes[key] = a, b  # a cycle tells nothing
            exprs = list(N.outline_exprs(node))
            if exprs and _apart(*self.both(exprs)).any():
                b = corners("redrawn")
            self.shapes[key] = a, b
        return self.shapes[key]

    def box(self, r) -> tuple:
        if (key := _box_of(r)) not in self.boxes:
            self.boxes[key] = self._box(r)
        return self.boxes[key]

    def _box(self, r) -> tuple:
        out = [], []
        for node in _subtree(r.node):
            shape = self.shape(node, r.channel == "anchor_box")
            if shape is None:
                continue
            for k, world in enumerate(self.world(node, r.frame)):
                out[k].append(shape[k] @ world[:3, :3].T + world[:3, 3])
        if not out[0]:
            return np.zeros(6), np.zeros(6)
        return tuple(np.concatenate([np.concatenate(v).min(0), np.concatenate(v).max(0)]) for v in out)


def _box_of(r) -> tuple:
    """Which box `r` reads a side of."""
    return id(r.node), r.channel, id(r.frame), r.drawing


class _Together(_Moved):
    """The same of a move that takes all its nodes as one, on the axes it `acts` on: by one step, or `to` "size", each larger
    about the scene's origin, by a factor for each axis, or to "turn", in the picture's plane. `held(node, property)` is what
    the clips before the move leave, or None."""

    def __init__(self, moves, base, held, seed, acts, to="step"):
        super().__init__(moves, base, (), seed)
        self.held, self.to, self.alongs = held, to, {}
        by = np.array([self.some(("by", i)) for i in range(3)])
        self.by = np.where(acts, by, 0.)
        c, s = np.cos(by[0]), np.sin(by[0])
        self.map = np.array([[c, -s, 0.], [s, c, 0.], [0., 0., 1.]]) if to == "turn" else np.diag(self.by + 1.)

    def moved(self, node, name, a, b) -> np.ndarray:
        if id(node) not in self.moves:
            return b
        already = _apart(a, b)
        if name == "translation" and self.to == "step":
            if (goes := self.along(node)) is not None:
                already = already | goes[0]
            return np.where(already, b, b + np.linalg.solve(self.world(node.parent, None)[0][:3, :3], self.by))
        if name == "translation":
            return np.where(already, b, self.map @ b)
        if name == {"size": "scale", "turn": "angle"}.get(self.to):
            return np.where(already, b, b + self.some(("by", 0)) if name == "angle" else b * (self.by + 1.))
        return b

    def along(self, node) -> tuple | None:
        """`(moves, stays, rests)`, for each of the scene's axes, of a path whose points follow values: whether all it draws
        moves by the step because of what it reads, whether none does, and whether the middle does not."""
        if id(node) not in self.alongs:
            self.alongs[id(node)] = None  # a cycle tells nothing
            if (points := self.outline(node)) is not None:
                (t, u), *linear = (self._own(node, p) for p in PLACING)
                at = [p @ np.array(linear_part(q, a[0], *rest)).T + place for p, place, (q, a, *rest) in zip(
                    points, (t, u), zip(*linear))]
                A = self.world(node.parent, None)[0][:3, :3]
                go, middle = ((x[1] - x[0]) @ A.T for x in (at, [(p.min(0) + p.max(0)) / 2 for p in at]))
                self.alongs[id(node)] = *(~_apart(go, by).any(axis=0) for by in (self.by, np.zeros(3))), ~_apart(middle, np.zeros(3))
        return self.alongs[id(node)]

    def _own(self, node, name) -> tuple:
        base = _components(self.base(node, name))
        if name != "translation" and node.clips(name) and (v := self.held(node, name)) is not None:
            return (np.array(v),) * 2
        return self.found(node, name, base, np.array([self.some(((id(node), name), i)) for i in range(len(base))]))

    def shape(self, node, anchors=False):
        return super().shape(node, anchors) if (points := self.outline(node)) is None else points


def _outline_of(node) -> tuple:
    """The expressions that the outline of a path is computed from."""
    if isinstance(node, (N.ExprPath, N.LinearPath)):
        return node.points
    return tuple(node.components) if isinstance(node, N.ParametricCurve) else ()


_STILL, _STEPS = (0., 0., 0.), ((1., 0., 0.), (0., 1., 0.), (0., 0., 1.))
# The value rules of what outlines are mostly made of, quicker than the engine's own (`X._EVAL`): on arbitrary numbers.
_QUICK = {X.Op.Neg: lambda a: -a, X.Op.Add: lambda a, b: a + b, X.Op.Sub: lambda a, b: a - b, X.Op.Mul: lambda a, b: a * b,
          X.Op.Div: lambda a, b: a / b if b else math.nan, X.Op.Sqrt: lambda a: math.sqrt(a) if a >= 0 else math.nan,
          X.Op.Lt: lambda a, b: a < b, X.Op.Select: lambda c, a, b: a if c else b}


def _steps(exprs, goes) -> list | None:
    """How far each of `exprs` goes along each axis where the boxes it reads with `goes[id(read)]` go by 1 along each of
    their own and nothing else changes; None where that takes another rule than those here. What rests and scales what goes
    counts as an arbitrary number, so what comes out whole does so whatever the reads are."""
    some = random.Random(2)

    def step(e, args):
        """`(its step, its value)`"""
        if not args:
            return _STEPS[e.owner.component % 3] if e.op == X.Op.Read and goes.get(id(e.owner)) else _STILL, \
                float(e.value) if e.op == X.Op.Const else some.uniform(.5, 2.) if e.op in (X.Op.Read, X.Op.Param, X.Op.Time) \
                else math.nan
        values = [v for _, v in args]
        if any(v != v for v in values):
            v = math.nan
        elif (rule := _QUICK.get(e.op)) is not None:
            v = rule(*values)
        else:
            try:
                v = float(X._EVAL[e.op](*map(np.float64, values)))
            except KeyError:  # a loop, a table
                v = math.nan
        by = [b for b, _ in args]
        if by.count(_STILL) == len(by):
            return _STILL, v
        out = None
        if e.op == X.Op.Neg:
            out = tuple([-x for x in by[0]])
        elif e.op == X.Op.Add:
            out = tuple([x + y for x, y in zip(*by)])
        elif e.op == X.Op.Sub:
            out = tuple([x - y for x, y in zip(*by)])
        elif e.op == X.Op.Mul and _STILL in by:
            k = by.index(_STILL)
            out = tuple([values[k] * x for x in by[1 - k]])
        elif e.op == X.Op.Div and by[1] == _STILL and values[1]:
            out = tuple([x / values[1] for x in by[0]])
        elif e.op in (X.Op.Min, X.Op.Max) or e.op == X.Op.Select and by[0] == _STILL:
            out = by[-1] if all(abs(x - y) < 1e-9 for x, y in zip(*by[-2:])) else None
        if out is None or out[0] != out[0]:
            return None
        return out if max(map(abs, out)) > 1e-9 else _STILL, v

    done, stack = {}, [*exprs]
    with np.errstate(all="ignore"):
        while stack:
            if id(e := stack[-1]) in done:
                stack.pop()
            elif todo := [a for a in e.args if id(a) not in done]:
                stack += todo
            elif (found := step(e, [done[id(a)] for a in e.args])) is None:
                return None
            else:
                done[id(e)] = found
                stack.pop()
    return [done[id(e)][0] for e in exprs]


def _joined(node, place, known, goes) -> np.ndarray | None:
    """The axes on which `node`, whose place is `place`, goes by the step of the boxes that this and its outline read, where
    these are both of the picture's plane; else None. `goes(read)` says of a read whether it goes, or None where that isn't
    plain. `known`: what each outline depends on, by its node."""
    source = node.terms if isinstance(node, N.LinearPath) else _outline_of(node)
    held = known.get(id(node))
    if held is None or held[1] is not source or any(
            a is not b and (isinstance(a, X.Expr) or isinstance(b, X.Expr)) for a, b in zip(held[2], place)):
        exprs, boxes, upto = [X.lift(e) for e in _outline_of(node)], {}, []
        for given in exprs, [v for v in place if isinstance(v, X.Expr)]:
            for e in X.leaves(*given):
                if e.op == X.Op.Read and not (r := e.owner).captured:
                    boxes.setdefault(_box_of(r) if r.channel in ("points_box", "anchor_box") else r._key(), []).append(r)
            upto.append(len(boxes))
        known[id(node)] = held = node, source, place, exprs, upto[0], [*boxes.values()], {}
    _, _, _, exprs, n, boxes, found = held
    which = tuple([goes(reads[0]) for reads in boxes])
    if None in which or True not in which[:n]:
        return None
    if which not in found:
        steps = _steps([*exprs, *(X.lift(v) if isinstance(v, X.Expr) else X.const(0.) for v in place)],
                       {id(r): g for reads, g in zip(boxes, which) for r in reads})
        found[which] = None
        if steps is not None:
            steps, away = np.array(steps[:-3]), np.array(steps[-3:])
            if isinstance(node, N.LinearPath):
                at = np.cumsum([0, *(len(values) for _, values in node.terms)])
                steps = sum(np.tensordot(np.asarray(m), steps[i:j].reshape(-1, 2, 3), 1) for (m, _), i, j in zip(node.terms, at, at[1:]))
            steps = steps.reshape(-1, len(exprs) if isinstance(node, N.ParametricCurve) else 2, 3)
            deep = not _apart(away[2], _STEPS[2]).any()  # an outline is flat: only its place goes out of the plane
            if steps.shape[1] == 2 and not _apart(steps + away[:2], _STEPS[:2]).any() and (deep or not away[2].any()):
                found[which] = np.array([True, True, deep])
    return found[which]


def _at_clock(some, p, e) -> float:
    """What `some` gives for `e`, a change's own progress being `p`."""
    return p if e.op == X.Op.Param and e.index == 0 else some.leaf(e)


_AWAY = SimpleNamespace(value=lambda p, cur: tuple(v + 1. for v in cur))  # a change of every component, by some amount
_EVERY = np.ones(3, dtype=bool)
ITS_PLACE = "its place"  # of what an edit is to move no more than the middle of (`Along.left_alone`)


class Along:
    """What of one edit goes along by itself, of the paths in it whose outline is computed from other nodes of it: such a
    path is drawn anew from where those have gone, as large and as turned as that makes it. `held(node, property)` is what
    the clips before the edit leave, or None. Kept for all the paths of the edit, which mostly read the same nodes;
    `outlines` (`_joined`) for those of the film."""

    def __init__(self, moves, base, held=lambda node, prop: None, outlines=None):
        self.moves, self.base, self.held, self.tries, self.known, self.touched = moves, base, held, {}, {}, {}
        self.outlines, self.goes, self.stands, self.plain = {} if outlines is None else outlines, {}, {}, {}
        self.joined, self.alike = {}, {}
        self.some, self.found = ([_Numbers(partial(_at_clock, _Some(1), p), fixed) for p in _CLOCK] for fixed in (None, _Some(3)))

    def _is_plain(self, node) -> bool:
        """Whether no value places, turns, sizes or shapes `node`."""
        if id(node) not in self.plain:
            self.plain[id(node)] = not any(isinstance(v, X.Expr) for p in PLACING for v in _components(self.base(node, p))) and \
                not N.outline_exprs(node)
        return self.plain[id(node)]

    def _goes(self, r) -> bool | None:
        """Whether the edit takes all that `r` reads the box of along as one; None where that isn't plain."""
        if r.channel == "property":
            return None if id(r.node) in self.moves or any(
                isinstance(v, X.Expr) for v in _components(self.base(r.node, r.node.property_names()[r.property]))) else False
        if r.channel == "world" or r.frame is not None:
            return None
        if (key := _box_of(r)) not in self.goes:
            found, above, by = set(), r.node.parent, 0
            while above is not None:
                by, above = by + (id(above) in self.moves) + 2 * (not self._is_plain(above)), above.parent
            stack = [(r.node, by)]
            while stack:
                n, by = stack.pop()
                by += id(n) in self.moves
                if by > 1 or not self._is_plain(n):
                    self.goes[key] = None
                    return None
                if not (isinstance(n, (N.Group, N._Container, Tracker)) or isinstance(n, N.Path) and not len(n.points)):
                    found.add(by == 1)
                stack += [(c, by) for c in n.children]
            self.goes[key] = None if len(found) > 1 else True in found
        return self.goes[key]

    def _stands_plainly(self, node) -> bool:
        """Whether what `node` draws is turned and sized as it was made, and its place one in the scene's coordinates."""
        def whole(n):
            for p in LINEAR:
                at = _components(self.base(n, p)) if n is not node or not n.clips(p) else self.held(n, p)
                if at is None or any(isinstance(v, X.Expr) for v in at) or tuple(at) != UNPLACED[p]:
                    return False
            return n is node or not any(isinstance(v, X.Expr) for v in _components(self.base(n, "translation")))

        above = node.parent
        while above is not None:
            if id(above) not in self.stands:
                self.stands[id(above)] = id(above) not in self.moves and not isinstance(above, N._Container) and whole(above)
            if not self.stands[id(above)]:
                return False
            above = above.parent
        return whole(node)

    def same(self, v, x) -> bool:
        """Whether the edit of a value from `x` to `v` leaves it as it is."""
        if v is x:
            return True
        if (key := (id(v), id(x))) not in self.alike:  # one expression for all that the edit takes about one point
            # First with what the two share as it is, and only then with all of it worked out.
            self.alike[key] = v, x, any(not any(_apart(some([v]), some([x])).any() for some in tries) for tries in (self.found, self.some))
        return self.alike[key][2]

    def touches(self, node) -> np.ndarray:
        """The axes on which the edit moves anything of `node`."""
        if id(node) not in self.touched:
            acts = np.zeros(3, dtype=bool)
            for prop, c in self.moves[id(node)][1].items():
                if c.silent:
                    continue
                if prop not in ("translation", "scale"):
                    acts = _EVERY
                    break
                cur = tuple(X.param(i + 1) for i in range(3))
                for some in self.some:
                    acts |= _apart(some(c.value(X.param(), cur)), some(cur))
            self.touched[id(node)] = acts
        return self.touched[id(node)]

    def _try(self, seed, acts, to):
        if (key := (seed, tuple(acts), to)) not in self.tries:
            every = {i: (n, dict.fromkeys(("translation", "scale", "angle"), _AWAY)) for i, (n, _) in self.moves.items()}
            self.tries[key] = _Moved(every, self.base, (), seed) if to == "anywhere" else _Together(
                self.moves, self.base, self.held, seed, acts, to)
        return self.tries[key]

    def left_alone(self, node, acts=None, *, sizes=False, turns=False):
        """What the edit is to leave alone of `node`: a mask of the scene's axes on which it goes along; `ITS_PLACE` where it
        stands by itself and only its size or its turn is theirs; None where nothing of it is; and a string that says so
        where some of it goes along. `acts`: the axes on which the edit moves anything, asked of the edit where not given;
        `sizes`, `turns`: whether it sizes and turns."""
        if len(self.moves) < 2 or node.settled:
            return None
        if id(node) not in self.joined:
            goes = _joined(node, _components(self.base(node, "translation")), self.outlines, self._goes)
            self.joined[id(node)] = goes if goes is not None and self._stands_plainly(node) else None
        if (goes := self.joined[id(node)]) is not None:
            return goes
        acts = _EVERY if turns else self.touches(node) if acts is None else np.asarray(acts, dtype=bool)
        if (key := (id(node), tuple(acts), sizes, turns)) not in self.known:
            self.known[key] = self._found(node, acts, sizes, turns)
        return self.known[key]

    def _found(self, node, acts, sizes, turns):
        if not acts[:2].any() or not any(r.node is not node for r in _read_targets(
                [e for e in _outline_of(node) if isinstance(e, X.Expr)])):
            return None
        if not _apart(*self._try(0, _EVERY, "anywhere").outline(node)).any():
            return None
        goes, stays, rests = (np.all(x, axis=0) for x in zip(*(self._try(seed, acts, "step").along(node) for seed in range(2))))
        goes = goes & ~stays
        part = acts & ~goes & ~stays
        if (part & ~rests).any():
            return "goes only part of the way with"
        if (goes | ~acts)[:2].all():
            return goes | ~acts
        theirs = [_apart(*self._try(seed, acts, to).outline(node)).any(axis=0) for seed in range(2)
                  for to in ["size"] * sizes + ["turn"] * turns]
        if any(t[~goes].any() for t in theirs):
            return "is drawn in part from" if goes.any() else ITS_PLACE
        return goes if goes.any() else None


def left_to(c, writers, base, held=lambda node, prop, at: None, outlines=None):
    """What of `c`, a change of a node's place, turn or size, is left for the node where its outline is computed from what
    the same move takes along (`Along`): `c` itself, another change, or None. One that `places` its node says where it is
    to be, whatever its outline does. `outlines`: what is known of the paths of the film, a dictionary kept by the caller."""
    from palladion.mobject.animate import AnimationBuilder

    if c.places or not any(isinstance(e, X.Expr) for e in _outline_of(c.node)):
        return c
    said = []
    for w in writers:
        moves = getattr(w if isinstance(w, AnimationBuilder) or c.chain is None else c.chain, "_moved", None) or {}
        if id(c.node) not in moves:
            said.append((w, None))
            continue
        if (along := vars(w).get("_along")) is None or along.moves is not moves:
            w._along = along = Along(moves, base, partial(held, at=w), outlines)
        changes = {p for p, change in moves[id(c.node)][1].items() if not change.silent}
        said.append((w, along.left_alone(c.node, sizes="scale" in changes,
                                         turns=bool(changes & {"angle", "rotation"}))))
    if all(goes is None for _, goes in said):
        return c
    w, goes = next(x for x in said if x[1] is not None)
    if any(not np.array_equal(goes, other) for _, other in said):
        goes = "goes only at times with"
    if goes is ITS_PLACE:
        if c.prop != "translation":
            return None
        (M, middle) = _linear_found(c.node), _middle_read(c.node)
        arm = [sum(M[i][j] * middle[j] for j in range(3)) for i in range(3)]

        def of_middle(value):
            return lambda *args: tuple(v - a for v, a in zip(value(*args[:-1], tuple(x + a for x, a in zip(args[-1], arm))), arm))

        return replace(c, value=of_middle(c.value), finish=c.finish and of_middle(c.finish), tween=None, destination=None)
    why = goes if isinstance(goes, str) else None
    if why is None and c.prop not in ("translation", "scale"):
        if goes[:2].all() and (c.prop != "rotation" or c.level):
            return None
        why = "is drawn in the picture's plane from" if goes[:2].all() else "follows, on one axis,"
    if why is not None:
        if all(getattr(x, "introducer", False) or getattr(x, "remover", False) for x in writers) or ends_as_it_starts(c):
            return c  # it does not last: a little off while it plays is better than no film
        raise _drawn_partly(w, c.node, why)
    cur = tuple(X.param(i + 1) for i in range(3))
    if c.prop == "scale" and goes[:2].all() or all(
            g or along.same(v, x) for g, v, x in zip(goes, c.value(X.param(), cur), cur)):
        return None

    def kept(value):
        return lambda *args: tuple(x if g else v for g, v, x in zip(goes, value(*args), args[-1]))

    return replace(c, value=kept(c.value), finish=c.finish and kept(c.finish), tween=None, destination=None)


def _drawn_partly(writer, node, why) -> MoveRefused:
    from .compile import _name

    return MoveRefused("MANIM_FORM_UNSUPPORTED", f"{_called(writer)}: {drawn_partly(_name(node), why)}", *writer.site[:2])


def drawn_partly(name, why) -> str:
    return (f"{name} {why} another object of the group that is moved, which its outline reads (`.live`), so the move cannot be "
            "made of the two. Draw all of it from objects of the group (`P.Line(a.live.get_center(), b.live.get_center())`, "
            "`b` a `P.Dot(radius=0)` where nothing stands), or move the group without it")


# -- one move -------------------------------------------------------------------------------------
class Move:
    """One writer's move of live places. `base(node, property)` is a binding as the move finds it, and
    `clocks` the ids of the trackers whose `base` is the value they hold; `held` lists
    `(what the trackers hold that an earlier move went by, that move's writer)`, and `lay(node, property, at=writer)` is what
    the clips have left there as a writer starts, or None where no number is known."""

    def __init__(self, writer, chain, base, clocks=(), held=(), lay=lambda node, prop, at: None):
        from palladion.mobject.animate import AnimationBuilder

        self.writer, self.base, self.clocks, self.held, self.lay = writer, base, clocks, held, lay
        moves = (writer if isinstance(writer, AnimationBuilder) or chain is None else chain)._moved
        self.moves = {k: (n, {p: c for p, c in of.items() if not c.silent}) for k, (n, of) in moves.items()}
        self.tries, self.led, self.moved = None, None, {}
        self.own = {id(m) for n, _ in self.moves.values() for m in _subtree(n)}
        self.asks, self.ways, self.numbers = {}, {}, {}  # what the members' edits share is worked out once, by the id of each expression

    def expression(self, c, fn, progress) -> tuple:
        """`(edit, inputs)`: the recorded edit of a free input. Its parameters from 1 are the
        `inputs` in turn, each `(node, property, component)` of a binding as the move finds it."""
        node, prop = c.node, c.prop
        n = getattr(type(node), prop).components
        inputs = [(node, prop, i) for i in range(n)]
        live = tuple(X.param(i + 1) for i in range(n))
        out = tuple(map(X.lift, fn(progress, *live)))
        if let_go := self._let_go(c):
            return tuple(map(X.lift, fn(progress, *(node.read(prop, i, captured=True) if i in let_go else v
                                                    for i, v in enumerate(live))))), inputs
        if c.form is not None and c.form.general and prop != "translation":  # its turn, its lean and its size say each other
            out = X.replace_leaves(out, lambda e: self._live_input(node, e, inputs))
        if c.keeps:  # it says what the property is to follow, whatever else of the move that moves
            return out, inputs
        already = self._already(node, prop)
        if already.any():
            self._check_apart(c, out, already, inputs)
        if prop == "translation" and not already.all():
            out = self._own_place(node, fn, progress, out, inputs)
        held = live
        if prop == "translation" and already.any() and self._turns_or_sizes(node):
            held = self._in_place(node, fn, progress, live, inputs)
        return tuple(x if a else v for x, v, a in zip(held, out, already, strict=True)), inputs

    @staticmethod
    def _live_input(node, e, inputs):
        """What a captured read of `node`'s own turn, lean or size is as the move finds it at each instant."""
        if e.op != X.Op.Read or not e.owner.captured or e.owner.node is not node or e.owner.channel != "property":
            return None
        key = node, node.property_names()[e.owner.property], e.owner.component
        if key[1] not in LINEAR:
            return None
        if key not in inputs:
            inputs.append(key)
        return X.param(inputs.index(key) + 1)

    def _turns_or_sizes(self, node) -> bool:
        """Whether the move turns, leans or sizes `node` itself, and not only what it takes its turn and its size from."""
        def found(e):  # of `node` itself, as the move finds it
            r = e.owner if e.op == X.Op.Read else None
            if r is None or not r.captured or r.node is not node or r.channel != "property":
                return None
            return X.lift(_components(self.base(node, node.property_names()[r.property]))[r.component])

        for prop, c in self.moves[id(node)][1].items():
            if prop == "translation" or (moved := self._already(node, prop)).all():
                continue
            base = _components(self.base(node, prop))
            out = X.replace_leaves(tuple(map(X.lift, c.value(X.param(), base))), found)
            for p in _CLOCK:
                then = X.substitute(out, {0: X.const(p)})
                if any((_apart(t.both(base)[0], t.both(then)[0]) & ~moved).any() for t in self.tries):
                    return True
        return False

    def _in_place(self, node, fn, progress, live, inputs) -> tuple:
        """Where `node` goes when the move turns or sizes it and something it follows places it: its
        centre stays where it follows, so a shape drawn away from its node's origin is brought back."""
        if _drawn_about_origin(node):
            return live
        middle = _middle_read(node)
        M = self._linear_now(node, inputs) if self._turns(node) else _linear_found(node)
        arm = [sum(M[i][j] * middle[j] for j in range(3)) for i in range(3)]
        return tuple(x if m is a else x + (a - (m - o)) for x, a, m, o in
                     zip(live, arm, fn(progress, *arm), fn(progress, 0., 0., 0.), strict=True))

    # -- what already moves
    def _already(self, node, prop) -> np.ndarray:
        """The components of a binding that move with something else the same move places."""
        if (key := (id(node), prop)) not in self.moved:
            self.moved[key] = self._moves_already(node, prop)
        return self.moved[key].copy()

    def _moves_already(self, node, prop) -> np.ndarray:
        base = _components(self.base(node, prop))
        reads = _read_targets([e for e in base if isinstance(e, X.Expr)])
        out = np.zeros(len(base), dtype=bool)
        if len(self.moves) < 2 or all(r.node is node for r in reads):
            return out
        if self.tries is None:
            self.tries = [_Moved(self.moves, self.base, self.clocks, seed) for seed in range(4)]
            self.together, self.read = _Tries(self._before_and_after), set()
        got = np.array(np.broadcast_arrays(*self.together(base), np.zeros(2 * len(self.tries)))[:-1])
        if id(node) in self.read:  # some of what these read is `node` itself, which stays as it was
            for t in self.tries:
                out |= _apart(*t.both(base, but=node))
            return out
        return _apart(got[:, ::2], got[:, 1::2]).any(axis=1)

    def _before_and_after(self, e) -> list:
        """What `e` gives before and after the move, in one try after another."""
        if e.op != X.Op.Read or e.owner.captured:
            return [v for t in self.tries for v in (t.some.leaf(e),) * 2]
        self.read.add(id(e.owner.node))
        return [v for t in self.tries for v in t.read(e.owner)]

    def _check_apart(self, c, out, already, inputs) -> None:
        """Refuses a map that takes a free coordinate from one that follows something: that one has
        been moved already, and where it was is not held anywhere."""
        moved = [self._already(n, prop)[i] for n, prop, i in inputs]

        def mixes(seed, p) -> bool:
            some = _Some(seed)

            def at(shift):
                def leaf(e):
                    if e.op == X.Op.Param and e.index == 0:
                        return p
                    return some.leaf(e) + (shift if e.op == X.Op.Param and moved[e.index - 1] else 0.)

                return _numbers(out, leaf)

            return bool((_apart(at(0.), at(1.)) & ~already).any())

        if not any(mixes(seed, p) for seed, p in enumerate(_CLOCK)):
            return
        from .compile import _name

        names = "xyz" if c.prop == "translation" else [f"{c.prop}[{i}]" for i in range(len(already))]
        held, free = (" and ".join(n for n, a in zip(names, already) if bool(a) == side) for side in (True, False))
        name = _name(c.node)
        raise MoveRefused(
            "MANIM_FORM_UNSUPPORTED",
            f"{_called(self.writer)} turns {name} in one group with an object it follows: its {held} follows "
            f"that object, which the turn moves already, and its {free} does not, so the turn cannot be made of the two. "
            f"Turn the group without {name}, or let {name} follow in every direction "
            "(`label.always.next_to(dot)`, `P.Dot(dot.live.get_center())`)", *self.writer.site[:2])

    # -- a turn and a size that follow a value
    def _turns(self, node) -> bool:
        """Whether a value turns or sizes `node`, as the move finds it."""
        return any(isinstance(v, X.Expr) for prop in _LINEAR for v in _components(self.base(node, prop)))

    def _let_go(self, c) -> list:
        """Which components of `c.prop` the move says anew: they start from what it found, whatever was driving them."""
        if c is None or not self._turns(c.node):
            return []
        if c.places:
            return [*range(getattr(type(c.node), c.prop).components)]
        if c.prop != "scale" or _is_collection(self.writer.mobjects[0]):
            return []
        own = {id(m) for n, _ in self.moves.values() for m in _subtree(n)}

        def sizes(r) -> bool:  # the size the move found it at, which it divides by
            return r.captured and (id(r.node) in own and r.channel not in ("property", "world")
                                   or r.node is c.node and r.channel == "world" and r.component // 4 < 3)

        out = c.value(X.param(), tuple(X.param(i + 1) for i in range(3)))
        return [i for i, v in enumerate(out) if isinstance(v, X.Expr) and any(map(sizes, _read_targets([v])))]

    def _linear_now(self, node, inputs, found=()) -> np.ndarray:
        """The linear part of `node` as the move finds it at each instant, of parameters added to `inputs`; its sizes in
        `found` as they were captured."""
        from palladion.mobject.frame import lean_matrix, leans, matmul3, matrix
        from palladion.mobject.values import fold

        def now(prop, i):
            if prop == "scale" and i in found:
                return node.read(prop, i, captured=True)
            v = fold(_components(self.base(node, prop))[i])
            if not isinstance(v, X.Expr):  # what an earlier move left there, which a clip holds and no binding
                return node.read(prop, i, captured=True) if node.clips(prop) else v
            if (node, prop, i) not in inputs:
                inputs.append((node, prop, i))
            return X.param(inputs.index((node, prop, i)) + 1)

        a = now("angle", 0)
        c, s = X.cos(a), X.sin(a)
        turn = np.array([[c, -s, 0.], [s, c, 0.], [0., 0., 1.]], dtype=object)
        turned = matmul3(matrix([now("rotation", i) for i in range(4)]), turn)
        if leans(skew := [now("skew", i) for i in range(3)]):
            turned = matmul3(turned, lean_matrix(skew))
        return matmul3(turned, np.diag(np.array([now("scale", i) for i in range(3)], dtype=object)))

    def _middle(self, main) -> list | None:
        """The middle of the object whose node is `main`, as a point `main` carries; None where that is its origin. Of
        an object of one node, how that draws it. Of several, the middle of their box as the move finds it: a node reads
        no box of one beside it in its own coordinates."""
        from palladion.mobject.frame import affine_vector, inverse
        from palladion.mobject.membership import _is_root

        beside = [n for n, _ in self.moves.values() if n.parent is main.parent]
        if len(beside) < 2:
            return None if _drawn_about_origin(main) else _middle_read(main)
        frame = None if main.parent is None or _is_root(main.parent) else main.parent
        middle = []
        for i in range(3):
            lo, hi = ([n.read_box("anchor", i + side, captured=True, frame=frame) for n in beside] for side in (0, 3))
            low, high = lo[0], hi[0]
            for a, b in zip(lo[1:], hi[1:]):
                low, high = X.minimum(low, a), X.maximum(high, b)
            middle.append((low + high) * .5)
        at = [m - main.read("translation", i, captured=True) for i, m in enumerate(middle)]
        return affine_vector(inverse(_linear_found(main)), at, (0., 0., 0.))

    # -- an object's own place
    def _own_place(self, node, fn, progress, out, inputs) -> tuple:
        """`out`, an edit of `node`'s translation, with the captured place of the object it is part
        of made live; what that takes beside `node`'s own is added to `inputs`."""
        from palladion.mobject.frame import add, affine_vector, less

        subject = self.writer.mobjects[0]
        if not self._asks_places(out):
            return out
        if group := _is_collection(subject):
            main, goes = self._led()
            along = goes.get(id(node))
        else:
            main, along = self._main(subject, node), (True,) * 3
        if main is None or along is None:
            return out
        mine = [X.param(i + 1) for i in range(3)]
        if main is not node:
            inputs += [(main, "translation", i) for i in range(3)]
        driven = mine if main is node else [X.param(i + 4) for i in range(3)]
        since = [x - main.read("translation", i, captured=True) if along[i] else 0. for i, x in enumerate(driven)]
        rest = [node.read("translation", i, captured=True) if main is node and along[i] else mine[i] - since[i] for i in range(3)]
        entering = mine  # the translation the move is given
        middle = self._middle(main) if self._turns(main) else None
        if middle is not None:
            def arm(M):
                return affine_vector(M, middle, (0., 0., 0.))

            found, now = arm(_linear_found(main)), arm(self._linear_now(main, inputs))
            since = [add(s, less(b, a)) for s, a, b in zip(since, found, now)]
            if main is not node or group:
                rest = [mine[i] - since[i] for i in range(3)]
            else:
                sizes = self._let_go(self.moves[id(node)][1].get("scale"))
                given = arm(self._linear_now(node, inputs, sizes)) if sizes else now
                rest = [add(r, less(a, b)) for r, a, b in zip(rest, found, given)]
                if sizes:
                    entering = [add(x, less(a, b)) for x, a, b in zip(mine, now, given)]
        away = [X.param(len(inputs) + 1 + i) for i in range(3)]
        placed, added = self._kinds(self._gone(out, node, away), main, mine, driven, away, progress)
        full = self._gone(out, node, since)
        if entering is not mine:
            full = X.substitute(full, {i + 1: x for i, x in enumerate(entering)})
        if not (placed.any() or added.any()):
            return full
        held = tuple(fn(progress, *rest))  # from the place as it was captured
        out = []
        for x, v, s, f, p, a in zip(entering, held, rest, full, placed, added, strict=True):
            out.append(X.lift(v) if p else f if not a else x if v is s else x + (v - s))
        return tuple(map(X.lift, out))

    def _asks_places(self, exprs) -> bool:
        """Whether `exprs` read where something of the object stood as the move began."""
        known, stack = self.asks, [*exprs]
        while stack:
            if id(e := stack[-1]) in known:
                stack.pop()
            elif not e.args:
                r = e.owner if e.op == X.Op.Read else None
                known[id(e)] = e, r is not None and r.captured and id(r.node) in self.own and _is_place(r)
            elif todo := [a for a in e.args if id(a) not in known]:
                stack.extend(todo)
            else:
                known[id(e)] = e, any(known[id(a)][1] for a in e.args)
        return any(known[id(e)][1] for e in exprs)

    def _gone(self, exprs, node, since) -> tuple:
        """`exprs`, of an edit of `node`, with what the object's driver has added `since` (`_travels`)."""
        by = tuple(map(X.lift, since))
        key = id(node.parent), *map(id, by)
        if key not in self.ways:
            self.ways[key] = _travels(node, self.own, since), {}, by
        leaf, done, _ = self.ways[key]
        return X.replace_leaves(exprs, leaf, done=done)

    def _led(self) -> tuple:
        """`(node, {id(n): axes})`: a node that goes by what places the group, or the groups, that all here was in then, and
        the axes on which each `n` goes by that too, whatever it goes by beside it. On the others it goes by none of that, or
        something here goes by it in part, and then that is within the group for all. `(None, {})` where none does."""
        from palladion.mobject.frame import less
        from palladion.mobject.membership import CARRIER
        from palladion.mobject.values import fold

        if self.led is not None:
            return self.led
        self.led = None, {}
        # What is carried goes as its carrier does.
        nodes = [n for n, _ in self.moves.values() if getattr(n.parent, CARRIER, None) is None]
        notes = {id(n): _noted(n, self.writer) for n in nodes}
        if not nodes or not (shared := frozenset.intersection(*notes.values()) - {0}):
            return self.led
        still = {k: (v, by) for sources, by in self.held for k, v in sources.items()}
        some, sums, left = _Some(7), _Sum(), {}

        def ended(e):  # as the moves before this one have left it
            if e.op != X.Op.Read or e.owner.captured:
                return None
            if id(e.owner.node) in self.clocks:
                return _components(self.base(e.owner.node, "value"))[e.owner.component]
            if (of := still.get(id(e.owner.node))) is None:
                return None
            values, by = of
            return self._stood(values[e.owner.component], by, some)

        def goes_by(v) -> tuple:
            """`v`, and what it follows."""
            v = sums.left(fold(X.replace_leaves((X.lift(v),), ended, done=left, fold=True)[0]))
            return v, {e.owner._key() if e.op == X.Op.Read else e.op for e in X.leaves(v) if _is_live(e)} if isinstance(
                v, X.Expr) else set()

        at = {id(n): [goes_by(v) for v in _components(self.base(n, "translation"))] for n in nodes}
        for main in sorted(nodes, key=lambda n: notes[id(n)] != shared):
            # What places it alone too is taken for the group's where all go by it.
            its, its_own = at[id(main)], notes[id(main)] != shared
            if its_own and len(nodes) < 2 or not any(by for _, by in its):
                continue
            if self._turns(main):  # by a value: what goes with it is what is turned and sized with it, about whatever point
                if all(n.parent is main.parent for n in nodes) and self._as_one(nodes, ended):
                    self.led = main, dict.fromkeys(map(id, nodes), (True,) * 3)
                    break
                continue
            axes = []
            for i, (v, by) in enumerate(its):
                axes.append(on := set())
                for n in nodes if by else ():
                    if goes := self._goes(n, i, main, by, at[id(n)][i], lambda w: goes_by(less(w, v))[1]):
                        on.add(id(n))
                    elif goes is None or its_own:
                        on.clear()
                        break
            if any(axes):
                self.led = main, {id(n): [id(n) in on for on in axes] for n in nodes if n.parent is main.parent}
                break
        return self.led

    def _stood(self, e, at, some) -> float:
        """What the captured read `e` of how a node lies found as the writer `at` started. What a move writes counts on that
        (`Change.form`). Where it isn't known here it's an arbitrary number, but for each node one and the same, so that a way
        into a layer and the way back cancel."""
        if not (isinstance(e, X.Expr) and e.op == X.Op.Read and e.owner.captured and e.owner.channel in ("world", "property")):
            return some((id(at), e.owner._key() if isinstance(e, X.Expr) and e.op == X.Op.Read else id(e)))

        def found(n, p) -> list:
            vs, moves = _components(self.base(n, p)), bool(n.clips(p))
            if moves and (known := self.lay(n, p, at=at)) is not None:
                return list(known)
            if p == "scale" and moves and not any(isinstance(v, X.Expr) for v in vs) and all(vs):  # as even as it was made
                return [float(v) * some((id(at), id(n), p)) for v in vs]
            return [some((id(at), id(n), p, id(v) if isinstance(v, X.Expr) else i)) if moves or isinstance(v, X.Expr | N.FromCurrent)
                    else float(v) for i, v in enumerate(vs)]

        n = e.owner.node
        if e.owner.channel == "property":
            return found(n, n.property_names()[e.owner.property])[e.owner.component]
        M = np.identity(4)
        while n is not None and n is not e.owner.frame:
            t, q, a, *rest = (np.array(found(n, p)) for p in PLACING)
            if isinstance(n.parent, N._Container):
                t = t + [some((id(at), id(n), "slot", i)) for i in range(3)]
            own = np.identity(4)
            own[:3, :3], own[:3, 3] = linear_part(q, a[0], *rest), t
            M, n = own @ M, n.parent
        return float(M.T.ravel()[e.owner.component])

    def _as_one(self, nodes, ended) -> bool:
        """Whether what values do to the places of `nodes` is to put all of them through one map, as the group."""
        exprs = [v for n in nodes for p in PLACING for v in _components(self.base(n, p))]

        def maps(leaf, points):
            got = iter(_numbers(exprs, leaf))
            for p in points:
                t, q, a, *rest = (np.array([next(got) for _ in _components(self.base(nodes[0], prop))]) for prop in PLACING)
                yield p, t, np.array(linear_part(q, a[0], *rest))

        for seed, reach in enumerate((1., 1., 10., 10., 100., 100.)):
            some, (here, then) = _Some(seed), (np.random.default_rng((seed, k)) for k in range(2))
            point, drawn = here.uniform(-1., 1., 3), ({}, {})

            def leaf(e, k):
                if (v := ended(e)) is not None:
                    return float(v)
                if not _is_live(e):
                    return some.leaf(e)
                return drawn[k].setdefault(e.owner._key() if e.op == X.Op.Read else e.op, (here, then)[k].uniform(-reach, reach))

            try:
                its = [np.linalg.solve(A, point - t) for _, t, A in maps(lambda e: leaf(e, 0), nodes)]
            except np.linalg.LinAlgError:
                return False
            went = [t + A @ p for p, t, A in maps(lambda e: leaf(e, 1), its)]
            if any(_apart(w, went[0]).any() for w in went):
                return False
        return True

    def _goes(self, n, i, main, by, its, beside) -> bool | None:
        """Whether `n` goes by all that `main` goes `by` on the axis `i`, or by none of it; None where by a part. `its` is its
        place there and what that follows, and `beside(place)` what it follows beside `main`'s."""
        if n is main or self._already(n, "translation")[i]:
            return True
        if n.parent is main.parent and by.isdisjoint(beside(its[0])):
            return True
        return False if by.isdisjoint(its[1]) else None

    def _main(self, subject, node):
        """The node whose binding is the object's place: its own where it moves, else any of its
        parts where all move alike. None where the object as a whole stands still."""
        def alike(a, b) -> bool:
            if a is b:
                return True
            if a.parent is not b.parent:
                return False
            one, two = (_numbers([X.lift(x) - y for x, y in zip(*(_components(self.base(n, "translation"))
                                                                  for n in (a, b)), strict=True)],
                                 _Some(seed).leaf) for seed in (1, 2))
            return not _apart(one, two).any()

        own = subject.node
        if own is not None and id(own) in self.moves:
            if alike(own, node):
                return node
            live = any(isinstance(v, X.Expr) for v in _components(self.base(own, "translation")))
            return own if live and own.parent is node.parent else None
        return node if all(alike(n, node) for n, _ in self.moves.values()) else None

    def _kinds(self, full, main, mine, driven, away, progress) -> tuple:
        """Which components of the edit `full`, of an object `away` from where the move found it, end free of the driver,
        and which it only adds to."""
        if (key := (id(main), driven is mine, away[0].index, isinstance(progress, X.Expr))) not in self.numbers:
            self.numbers[key] = self._tried(progress, main, None if driven is mine else driven, away)
        clock, tries = self.numbers[key]
        got = np.array(np.broadcast_arrays(*tries([*full, *mine]), clock)[:-1])
        a, x, b, y = (got[k:k + 3, side] for side in (np.s_[::2], np.s_[1::2]) for k in (0, 3))  # as the move began, and since
        return ~_apart(a, b)[:, clock[::2] == 1.].any(axis=1), ~_apart(a - x, b - y).any(axis=1)

    def _tried(self, progress, main, driven, away) -> tuple:
        """`(the progress in each case, what puts numbers in for an edit's inputs in each)`: the cases go by two, as the driver
        stood when the move began, and since. `driven`: the parameters that are the driver's where the edit's own are not."""
        starts = {main.read("translation", i, captured=True).owner._key(): i for i in range(3)}
        clock = (*(_CLOCK if isinstance(progress, X.Expr) else ()), 1., 1., 1.)
        tries = [(p, _Some(seed)) for seed, p in enumerate(clock)]

        def leaf(e) -> list:
            if e.op == X.Op.Param and e.index == 0:
                return [p for p, _ in tries for _ in range(2)]
            if e.op == X.Op.Param:
                if any(e is x for x in away):
                    start, since = None, ("since", e.index - away[0].index)
                else:
                    i = (e.index - 1) % 3
                    start, since = ("start" if driven is None or e is driven[i] else "part", i), ("since", i)
                return [v for _, some in tries for at in (0. if start is None else some(start),) for v in (at, at + some(since))]
            if e.op != X.Op.Read:
                return [v for _, some in tries for v in (some.leaf(e),) * 2]
            if (i := starts.get(e.owner._key())) is not None:
                return [v for _, some in tries for v in (some(("start", i)),) * 2]
            (_, one), *others = tries
            asked, stood = one.asked, self._stood(e, self.writer, one)
            if one.asked == asked:  # it is known where that stood, and no number was made up
                return [stood] * (2 * len(tries))
            return [v for v in (stood, *(self._stood(e, self.writer, some) for _, some in others)) for _ in range(2)]

        return np.array([p for p, _ in tries for _ in range(2)]), _Tries(leaf)


def _linear_found(node) -> np.ndarray:
    """The linear part of `node` as the move found it."""
    return np.array([[node.read_world(4 * j + i, captured=True, frame=node.parent) for j in range(3)] for i in range(3)],
                    dtype=object)


def _middle_read(node) -> list:
    """The middle of what `node` draws, in its own coordinates, as the move found it."""
    return [(node.read_box("anchor", i, captured=True, frame=node)
             + node.read_box("anchor", i + 3, captured=True, frame=node)) * .5 for i in range(3)]


def _numbers_drawn(node) -> np.ndarray | None:
    """The points of a path of numbers."""
    if not isinstance(node, N.Path) or not len(node.points) or not all(
            isinstance(v, (int, float)) or getattr(v, "ndim", None) == 0 for v in node.points):
        return None
    return np.asarray(node.points, dtype=float).reshape(-1, 2)


def _bounds(node, anchors) -> np.ndarray | None:
    """The points of a path of numbers that lie furthest out, each way."""
    if (pts := _numbers_drawn(node)) is None:
        return None
    pts = _anchors(node, pts) if anchors else pts
    ways = np.arange(16) * np.pi / 8
    out = pts[np.unique((pts @ np.array([np.cos(ways), np.sin(ways)])).argmax(0))]
    return np.column_stack([out, np.zeros(len(out))])


def _drawn_about_origin(node) -> bool:
    """Whether `node` is a path of numbers that lies about its own origin."""
    if node.children or (pts := _numbers_drawn(node)) is None:
        return False
    return bool(np.abs(pts.min(0) + pts.max(0)).max() < 1e-9 or np.abs(_anchor_middle(node, pts)).max() < 1e-9)


def _anchors(node, pts) -> np.ndarray:
    """A path's anchors: the point each verb ends on."""
    takes = np.array([N.POINTS_TAKEN[int(v)] for v in node.verbs])
    return pts[np.cumsum(takes)[takes > 0] - 1]


def _anchor_middle(node, pts) -> np.ndarray:
    """The middle of the box of a path's anchors."""
    anchors = _anchors(node, pts)
    return (anchors.min(0) + anchors.max(0)) / 2


def moves_what_swings(writer, c) -> bool:
    """Whether `c`, a change `writer` makes, moves a node that a value turns or sizes about another point than the middle
    of what it draws. A move by that middle leaves a place that follows the value, though nothing said so before it, so
    all such moves are maps; but one that needs no middle stays a clip after a clip that holds (a spring's)."""
    return c.prop == "translation" and maps(writer, c.prop) and swings(c.node) and (
        not _held_clips(c.node) or _by_middle(c))


def ends_as_it_starts(c, at: float = 1.) -> bool:
    """Whether the edit `c` leaves its property as it found it, whatever that is: an entrance, an accent. `at`: whether it
    has it so at that progress."""
    for seed in (1, 2):
        some = _Some(seed)
        cur = tuple(some(i) for i in range(getattr(type(c.node), c.prop).components))
        try:
            end = c.value(at, cur) if c.finish is None or at < 1. else c.finish(cur)
            if _apart(_numbers(end if isinstance(end, (tuple, list)) else [end], some.leaf), np.array(cur)).any():
                return False
        except (TypeError, ValueError, AttributeError, ArithmeticError):
            return False  # an end that no numbers stand in for
    return True


def swings(node) -> bool:
    """Whether a value turns or sizes `node` about another point than the middle of what it draws."""
    from palladion.mobject.frame import numbers

    return not numbers(node) and not _drawn_about_origin(node)


def _held_clips(node) -> list:
    """The clips that leave `node` at a place of numbers, over whatever its binding says."""
    return [clip for clip in node.clips("translation") if not clip.release and not clip.additive]


def _by_middle(c) -> bool:
    """Whether the edit `c` of a place reads where its own node stands or how large that is."""
    out = c.value(X.param(), tuple(X.param(i + 1) for i in range(3)))
    own = {id(m) for m in _subtree(c.node)}
    return any(r.captured and id(r.node) in own and _is_place(r) for r in _read_targets(
        [e for e in out if isinstance(e, X.Expr)]))


def _noted(node, writer) -> frozenset:
    """What was noted of each word that has a value place what `node` draws, of those said before `writer` was played
    (`mobject.together.follows`)."""
    last = vars(writer).get("_play_seq", math.inf)
    return frozenset(note for when, note in getattr(node, LED, ()) if when < last)


def _is_collection(h) -> bool:
    from palladion.mobject.collection import Group

    return isinstance(h, Group) and not getattr(type(h), "ONE_OBJECT", False)


def _is_place(r) -> bool:
    """Whether a read tells where its node stands."""
    if r.channel == "property":
        return r.property == Node.translation.pid
    return r.channel != "world" or r.component // 4 == 3


def _travels(node, own, since):
    """For `replace_leaves`: each captured read of where a node of `own` stands, with what the
    object's driver has added `since`, in the coordinates `node` is placed in."""
    from palladion.mobject.membership import _is_root

    above = node.parent
    root = above is None or _is_root(above)

    def leaf(e):
        if e.op != X.Op.Read or not e.owner.captured or id(e.owner.node) not in own or not _is_place(e.owner):
            return None
        r = e.owner
        if r.channel == "property":
            return e + since[r.component] if r.node.parent is above else None
        axis = r.component - 12 if r.channel == "world" else r.component % 3
        if r.frame is above or (root and r.frame is None):
            return e + since[axis]
        if root or (r.frame is not None and all(m is not above for m in _subtree(r.frame))):
            return None  # in the coordinates of the object itself
        return e + sum(above.read_world(4 * j + axis, captured=True, frame=r.frame) * since[j] for j in range(3))

    return leaf


# -- the edits of a timeline ---------------------------------------------------------------------
_LINEAR, _PLACE = LINEAR, PLACING
_SHAPE = ("geometry", "trim_start", "trim_end", "choice")


class _Cuts:
    """Instants that share a frame, in the order they are played."""

    def __init__(self, compiler):
        self.compiler, self.known = compiler, {}

    def instant(self, iv) -> bool:
        """Whether `iv` has no frame: its length rounds to none, or its pins leave it none."""
        c = self.compiler
        frames = c._interval_frames(iv, solved) if (solved := c.__dict__.get("_solved")) else None
        return id(iv) in c.brief or (frames is not None and frames[0] == frames[1])

    def about(self, node, prop: str, iv):
        """The clips on `node.prop`, but for those that are known to have no part in the frame on which `iv` starts."""
        c = self.compiler
        frames = c._interval_frames(iv, solved) if (solved := c.__dict__.get("_solved")) else None
        return node.clips(prop) if frames is None else c.clips_about(node, prop, frames[0], frames[0])

    def follows(self, b, a) -> bool:
        """Whether instant `b` comes after instant `a`, at the same frame."""
        c, key = self.compiler, (id(b), id(a))
        if a is b or not self.instant(a) or not self.instant(b):
            return False
        if solved := c.__dict__.get("_solved"):  # the cheap answer first: most instants share no frame
            frames = [c._interval_frames(iv, solved) for iv in (a, b)]
            if None not in frames and frames[0][0] != frames[1][0]:
                return False
        if key not in self.known:
            items = [c.item_of.get(id(iv)) for iv in (a, b)]
            out = c.turns.get(id(a), (a,))[0] is None or all(x is not None and id(x) in c.places for x in items) and c.before(*items)
            if out:
                solved = c._frames(need=False)
                frames = [solved and c._interval_frames(iv, solved) for iv in (a, b)]
                out = None not in frames and frames[0][0] == frames[1][0]
            self.known[key] = out
        return self.known[key]


def _compose(node, clip, cuts) -> None:
    """Makes one step of `clip` and the one before it on the same property at the same frame,
    which the engine has no order for: `clip` starts from what that one left."""
    def whole(c) -> bool:
        return c.kind in ("tween", "progress") and not c.additive and not c.release

    if not cuts.instant(clip.interval):
        return
    for first in cuts.about(node, clip.prop.name, clip.interval):
        if not cuts.follows(clip.interval, first.interval):
            continue
        if not whole(first) or not whole(clip):
            return
        if clip.kind == "progress":
            if first.kind == "tween":
                if first.rate is not None and X._evaluate(X.substitute((first.rate,), {0: 1.})[0]) != 1.:
                    return
                end = first.end if isinstance(first.end, tuple) else (first.end,)
            else:
                end = X.replace_leaves(first.expr, lambda e: 1. if e.op == X.Op.Param and e.index == 0 else None)
            was, clip.expr = clip.expr, X.replace_leaves(clip.expr, lambda e, end=end: end[e.index - 1]
                                                         if e.op == X.Op.Param and e.index else None)
            carry_marks(cuts.compiler.s, was, clip.expr)
        node.drop_clip(first)


def _written(clip) -> list:
    """The expressions a clip is written with."""
    return [e for v in (clip.start, clip.end, clip.expr) for e in (v if isinstance(v, tuple) else (v,)) if isinstance(e, X.Expr)]


class _Before:
    """What an instant finds. A clip's captures at an instant are taken with every step of that
    instant applied but its own, so a scale would leave its own translation the box it has already
    scaled. Each capture that another step of the instant reaches is taken instead from a copy,
    kept off stage, of what it reads as the instant finds it."""

    def __init__(self, compiler, cuts, now, interval, live, lent=frozenset()):
        self.compiler, self.cuts, self.now, self.interval = compiler, cuts, now, interval
        self.lent = lent  # the things in figures' hands that take another shape (`shapes.Shapes.lent`)
        self.live = live  # {(id(node), property)}: the live places this instant edits, or a later one of its frame
        self.copies, self.earlier = {}, False  # whether it is what played before that reads the copies
        # What the instant's edits share is asked and written once, by `earlier`: what moves an expression, and the expression written, by
        # its id; and so is what the clips of the copies share.
        self._walked = []  # what `_sources` was given: an id holds as long as its expression
        self._live = {}  # id of an expression -> (it, whether it reads anything as it is at each moment)
        self._shared, self._asked, self._why = {}, {}, []  # (`_moved`'s answers; the clips it found as a read was asked about last)
        self._rewired = {}, {}, {}  # what an expression takes, by the ids of the nodes; what it is written as, of what is taken and of what is live
        self._clear: dict[int, set] = {}  # id(clip or None) -> what no step of the instant but that clip reaches
        self._solved = compiler.__dict__.get("_solved")
        self._at = self._solved and (f := compiler._interval_frames(interval, self._solved)) and f[0]  # its frame

    def take(self, clip) -> None:
        """Takes the captures of a clip of this instant as the instant finds them."""
        for name in ("start", "end", "expr"):
            v = getattr(clip, name)
            if isinstance(v, tuple) and any(isinstance(e, X.Expr) for e in v):
                now = self.expr(v, clip)
                carry_marks(self.compiler.s, v, now)
                setattr(clip, name, now)

    def expr(self, exprs, but=None) -> tuple:
        """`exprs`, what `but` (a clip, or None) is computed from: as they are where no other step moves what they read, else with
        all that is moved read from the copies, so that the members of a group, each moved by its own step, share what they read."""
        movers, written = self._shared.setdefault(self.earlier, ({}, {}))
        if but is not None and all(self._mover(e, movers) in (None, id(but)) for e in exprs if isinstance(e, X.Expr)):
            return tuple(map(X.lift, exprs))
        return self._read_before(exprs, lambda r: r.captured, None, written)

    def _mover(self, e, known: dict):
        """The one step of the instant that moves what `e` takes as it starts, by its clip's id: None where none does, "several" where
        more than one do."""
        stack = [e]
        while stack:
            if id(x := stack[-1]) in known:
                stack.pop()
            elif x.op == X.Op.Read:
                self._why, by = [], None
                if x.owner.captured and self._moved(x.owner, None):
                    by = id(self._why[0]) if len(self._why) == 1 and not self._moved(x.owner, self._why[0]) else "several"
                known[id(x)] = x, by
            elif todo := [a for a in x.args if id(a) not in known]:
                stack.extend(todo)
            else:
                by = {known[id(a)][1] for a in x.args} - {None}
                known[id(x)] = x, None if not by else by.pop() if len(by) == 1 else "several"
        return known[id(e)][1]

    def capture(self, node, d) -> None:
        """The same of `d`, an outline `node` takes at this instant: where `node` stands, and what its ends draw."""
        def found(n, channel):
            r = N.ReadTarget(n, channel, Node.translation.pid, 0, False)
            return self._copy(r) if self._reached(r, None) else n

        if (at := found(node, "world")) is not node:
            d.place = at
        for role in ("source", "target"):
            end = getattr(d, role)
            move = tuple(X.lift(x) for x in end.move)
            setattr(d, role, replace(end, node=end.node and found(end.node, "anchor_box"),
                                     move=self._read_before(move, lambda r: True) if move else ()))

    def _read_before(self, exprs, which, but=None, done=None) -> tuple:
        shapes = self.compiler.__dict__.get("shapes")
        ways = () if shapes is None else shapes.ways  # what holds one is written at this instant, from what it finds

        moved = partial(self._moved, but=but)

        def before(r):
            return X.read(replace(r, node=self._copy(r), frame=r.frame and self.copies[id(r.frame)])) if moved(r) else X.read(r)

        def leaf(e):
            if e.op != X.Op.Read or not which(e.owner) or id(e.owner.node) in ways:
                return None
            if (its := self._stand_ins(e.owner)) == [e.owner]:
                return before(e.owner) if moved(e.owner) else None
            return reduce(X.minimum if e.owner.component < 3 else X.maximum, map(before, its)) if any(map(moved, its)) else None

        return X.replace_leaves(exprs, leaf, done=done)

    def _moved(self, r, but) -> bool:
        """Whether a step of the instant other than `but` moves what `r` reads, or that by which a part of it stands that has
        become nothing."""
        if (got := self._asked.get(key := (r, id(but)))) is None:
            shapes, why, self._why = self.compiler.__dict__.get("shapes"), self._why, []
            moved = self._reached(r, but) or shapes is not None and bool(shapes._gone) and r.channel.endswith("_box") and r.drawing is None and any(
                self._stands_by(n, but) is not None for n in _subtree(r.node))
            self._asked[key] = got = moved, self._why
            self._why = why
        self._why += got[1]
        return got[0]

    def _stands_by(self, node, but=None):
        """The leaf by which `node`, which has become nothing, stands then, where a step of the instant other than `but` moves
        that; or None."""
        leaf = self.compiler.shapes.stands_by(node, self.compiler.item_of.get(id(self.interval)))
        return leaf if leaf is not None and self._reached(N.ReadTarget(leaf, "anchor_box", Node.translation.pid, 0, False), but) else None

    # -- what the instant's steps reach
    def _late(self, iv) -> bool:
        """Whether the instant does not find what `iv` does: its own steps (but for one at which its item is over), those of a
        later instant at the same frame, and those of one that moves the same object in no order with it."""
        c = self.compiler
        mine = c.item_of.get(id(self.interval))
        return iv is self.interval or mine is not None and c.item_of.get(id(iv)) is mine and (
            id(self.interval) not in c.ends or id(iv) in c.ends) or \
            id(iv) in self.compiler.moves.instants.get(id(self.interval), ()) or \
            self.cuts.follows(iv, self.interval)

    def _after(self, iv) -> bool:
        """Whether `iv` begins once the instant is over: nothing that reads what it finds sees it."""
        c = self.compiler
        here, there = (c.item_of.get(id(x)) for x in (self.interval, iv))
        if None in (here, there):  # what goes along with another begins and ends at instants of no item
            return self._late(iv) or (frames := self._frames(iv)) is not None and frames[0] > self._at
        return self._late(iv) or all(id(x) in c.places for x in (here, there)) and c.before(here, there)

    def _changed(self, node, prop, but=None) -> bool:
        if self.earlier or (id(node), prop) in self.live:
            return (id(node), prop) in self.live
        clips = self.cuts.about(node, prop, self.interval)
        if (c := next((c for c in clips if c is not but and self._here(c.interval) and self._late(c.interval)), None)) is not None:
            self._why.append(c)
            return True
        # An earlier step of the frame gives way to this instant's own (`_compose`): the copy keeps it.
        return any(c.interval is self.interval for c in clips) and any(
            self.cuts.follows(self.interval, c.interval) for c in clips)

    def _frames(self, iv):
        return None if self._at is None else self.compiler._interval_frames(iv, self._solved)

    def _here(self, iv) -> bool:
        """Whether `iv` may be a step of the instant's frame. One that lasts is none: the engine leaves out of what is taken
        here what starts here and lasts (captures.h, state 2)."""
        if (frames := self._frames(iv)) is None:  # no solve: what is a frame long or more lasts
            return self.compiler.fixed_flicks.get(id(iv), 0) < self.compiler.core.frame
        return frames == (self._at, self._at)

    def _elsewhere(self, iv) -> bool:
        """Whether what a clip of `iv` reads has no part in what the instant finds: it ended before, or is yet to begin."""
        return not self.earlier and (frames := self._frames(iv)) is not None and (frames[1] < self._at or frames[0] > self._at)

    def _reached(self, r, but) -> bool:
        """Whether a step of the instant other than `but` moves what `r` reads."""
        clear, seen = self._clear.setdefault(id(but), set()), set()
        if self._reaches(r, but, clear, seen):
            return True
        clear |= seen
        return False

    def _stand_ins(self, r) -> list:
        """The live read `r` of a box by those of what has taken the place of its node as the instant comes (`followers`)."""
        item = self.compiler.item_of.get(id(self.interval))
        if r.captured or item is None or not r.channel.endswith("_box") or r.drawing is not None:
            return [r]
        return self.compiler.lens.followers.now(r, item)

    def _gives_way(self, r) -> bool:
        """Whether another takes the place of what the live read `r` is of, at this frame and after this instant."""
        lens = self.compiler.lens
        return not r.captured and any(self._here(iv) and self._late(iv) for iv in (
            lens.interval(change.item) for change in lens.followers.gone.get(id(r.node), ())))

    def _reaches(self, r, but, clear, seen) -> bool:
        if self._gives_way(r):
            return True
        parts = []
        if r.channel == "property":
            parts.append((r.node, (r.node.property_names()[r.property],)))
        else:
            above, n = r.frame is None or r.frame is not r.node, r.node
            while n is not None and above and n is not r.frame:  # a matrix is captured whole, whatever part is read
                if self.lent and id(vars(n).get("_lent")) in self.lent:
                    return True
                parts.append((n, _PLACE))
                n = n.parent
            if r.drawing is not None:  # of one outline of the node, whichever it shows
                parts.append((r.node, tuple(p for p in _SHAPE if p != "choice")))
            elif r.channel != "world":
                parts += [(m, (*(_PLACE if m is not r.node else ()), *_SHAPE)) for m in _subtree(r.node)]
        for node, props in parts:
            names = node.property_names().values()
            for prop in props:
                key = id(node), prop, r.drawing if node is r.node and prop == "geometry" else None
                if prop not in names or key in seen or key in clear:
                    continue
                seen.add(key)
                if self._changed(node, prop, but):
                    return True
                if any(self._reaches(y, but, clear, seen) for x in self._sources(node, prop, key[2], clear, seen) for y in self._stand_ins(x)):
                    return True
        return False

    def _sources(self, node, prop, drawing, clear, seen):
        """What `node`'s `prop` is computed from as that is at each moment: but for what was `seen`, or found `clear`."""
        values = [] if prop == "geometry" else [*_components(self._base(node, prop))]
        if prop in ("geometry", "choice"):  # a glyph has the second alone
            values += N.outline_exprs(node, drawing)
        for c in node.clips(prop) if self.earlier else self.cuts.about(node, prop, self.interval):
            for v in () if self._elsewhere(c.interval) else (c.start, c.end, c.expr):
                values += v if isinstance(v, tuple) else (v,)
        self._walked.append(stack := [v for v in values if isinstance(v, X.Expr)])
        stack = stack[::-1]
        while stack:
            if (key := id(e := stack.pop())) in seen or key in clear or not self._any_live(e):
                continue
            seen.add(key)
            if e.op == X.Op.Read:
                yield e.owner
            stack.extend(reversed(e.args))

    def _any_live(self, e) -> bool:
        """Whether `e` reads anything as it is at each moment. What many share is asked once."""
        known, stack = self._live, [e]
        while stack:
            if id(x := stack[-1]) in known:
                stack.pop()
            elif not x.args or not x.has_time:
                known[id(x)] = x, x.op == X.Op.Read and not x.owner.captured
            elif todo := [a for a in x.args if id(a) not in known]:
                stack.extend(todo)
            else:
                known[id(x)] = x, any(known[id(a)][1] for a in x.args)
        return known[id(e)][1]

    def _base(self, node, prop):
        return self.now[id(node), prop][1] if (id(node), prop) in self.now else node.base(prop)

    # -- the copies
    def _copy(self, r):
        """The copy of `r.node`, made with what `r` reads above it that a group cannot stand for:
        an owner the instant moves too, the rows that place it, and the frame it answers in."""
        top, n = r.node, r.node.parent
        if r.channel != "property" and r.frame is not r.node:
            while n is not None and n is not r.frame:
                if isinstance(n, N._Container) or any(
                        self._reached(n.read(prop).owner, None) for prop in _PLACE):
                    top = n
                n = n.parent
            top = r.frame or top
        while isinstance(top, N.Glyph):  # a letter is drawn in its text alone
            top = top.parent
        if any(id(n) not in self.copies for n in (r.node, top)):
            self._keep(top)
        return self.copies[id(r.node)]

    def _keep(self, top) -> None:
        core = self.compiler.core
        copy = top.copy(keep_clip=lambda c: c.prop is not Node.visible and not self._after(c.interval))
        copy.visible = False
        for n in _subtree(copy) if self.compiler.brief else ():  # two steps of this frame, of which the original has yet to be made one
            for clip in n.clips():
                if id(clip.interval) in self.compiler.brief:
                    _compose(n, clip, self.cuts)
        for n in _subtree(copy):  # the outlines it is yet to take, the last of them, are not drawn here
            while getattr(n, "drawings", ()) and self._after(n.drawings[-1].during):
                N.undraw(n)
        pairs = list(zip(_subtree(top), _subtree(copy), strict=True))
        within = {id(old): new for old, new in pairs}
        self.copies.update(within)
        shapes = self.compiler.__dict__.get("shapes")
        for old, new in pairs if shapes is not None else ():  # and what stands for it where it has become nothing
            shapes.copied(old, new, self.copies)
            if (leaf := self._stands_by(old)) is not None and id(leaf) not in self.copies:
                self._copy(N.ReadTarget(leaf, "anchor_box", Node.translation.pid, 0, False))
        self._kept_for(within.values())
        self._holder(top.parent).add(copy)
        for pose in list(core._layout_poses):
            if id(pose.container) in within and not self._after(pose.during):
                core._layout_poses.append(replace(
                    pose, container=within[id(pose.container)],
                    sets=tuple((within[id(n)], *rest) for n, *rest in pose.sets)))
        for old, new in pairs:
            for prop in old.property_names().values():
                if (id(old), prop) in self.now:
                    v = self._base(old, prop)
                    setattr(new, prop, v[0] if len(v) == 1 else v)
            self._rewire(old, new)
            self._shown(old, new)

    def _shown(self, old, new) -> None:
        """Has a copy show what the original does as the instant finds it, where a later instant of the frame has it show another:
        one frame has one step of that (`Compiler.write_ranks`), the last."""
        c, item = self.compiler, self.compiler.item_of.get(id(self.interval))
        if item is None or "shapes" not in vars(c) or not getattr(new, "drawings", ()) or not any(
                self._here(clip.interval) and self._after(clip.interval) for clip in old.clips("choice")):
            return
        shows, last = c.shapes.shows(old, item), next(reversed(new.clips("choice")), None)
        now = new.base("choice") if last is None else last.end
        if shows is not None and shows != (now[0] if isinstance(now, tuple) else now):
            new.tween("choice", start=shows, to=shows, during=self.interval)

    def _rewire(self, old, node) -> None:
        """Makes a copy follow what the original does as the instant finds it, and an earlier
        instant's clip, whose captures leave out only the clip itself, capture the copy."""
        family, owner = [*_subtree(old)], old.parent
        while owner is not None:
            family.append(owner)
            owner = owner.parent
        within = {id(n): self.copies[id(n)] for n in family if id(n) in self.copies}
        takes, taken, lives = self._rewired

        def carried(e):  # what the clip's own node moves: its items, the box of a row it is in, and what stands as it does
            if e.op != X.Op.Read or not e.owner.captured:
                return None
            r = e.owner
            if id(r.node) in within:
                return X.read(replace(r, node=within[id(r.node)], frame=r.frame and within.get(id(r.frame), r.frame)))
            if r.channel not in ("property", "world") and self._reached(r, None):
                return X.read(replace(r, node=self._copy(r), frame=r.frame and self.copies[id(r.frame)]))
            return None

        def before(v):
            exprs = v if isinstance(v, tuple) else (v,)
            if not any(isinstance(e, X.Expr) for e in exprs):
                return v
            out = self._read_before(exprs, lambda r: not r.captured, None, lives)
            return out if isinstance(v, tuple) else out[0]

        def of_mine(e) -> bool:
            if id(e) not in takes:
                takes[id(e)] = e, {id(r.node) for r in _read_targets([e]) if r.captured}
            return not within.keys().isdisjoint(takes[id(e)][1])

        for prop, _ in node.authored_exprs():
            setattr(node, prop, before(node.base(prop)))
        _redraw(node, before)
        if (course := old.__dict__.get("course")) is not None:
            course.kept_by(node, before, self.copies)
        for clip in node.clips():
            for name in ("start", "end", "expr"):
                v = getattr(clip, name)
                if isinstance(v, tuple) and any(isinstance(e, X.Expr) for e in v):
                    if self.cuts.instant(clip.interval):
                        v = X.replace_leaves(v, carried, done=None if any(isinstance(e, X.Expr) and of_mine(e) for e in v) else taken)
                    setattr(clip, name, before(v))

    def _kept_for(self, nodes) -> None:
        """Only the clips of this instant read `nodes`, as it finds them."""
        kept = self.compiler.__dict__.setdefault("_kept_for", {})
        kept.update((id(n), self.compiler.item_of.get(id(self.interval))) for n in nodes)

    def _holder(self, owner):
        """A group that stands as `owner` stood, for a copy of what it holds."""
        root = self.compiler.core.root
        if owner is None or owner is root:
            return root
        key = "holder", id(owner)
        if key not in self.copies:
            held = N.Group()
            held.visible = False
            self.copies[key] = held
            self._kept_for((held,))
            self._holder(owner.parent).add(held)
            for prop in _PLACE:
                n = getattr(type(owner), prop).components
                value = tuple(owner.read(prop, i) for i in range(n))
                setattr(held, prop, value if n > 1 else value[0])
        return self.copies[key]


def _redraw(node, by) -> None:
    """Makes the outline of `node`, a copy, follow `by(expressions)` of what it follows."""
    if isinstance(node, N.PathSwitch):  # its alternates are the original's, which a copy shares
        node.alternates = tuple(a.copy() for a in node.alternates)
    N.replace_outline_exprs(node, by)


class Given:
    """What the parameters of a move's edits are bound to. The first `n` are the edit's own, and those after them another's, the
    same for all members of a group: what holds none but these is written once for all."""

    def __init__(self, fold: bool = False):
        self.fold, self.shared = fold, {}

    def __call__(self, exprs, own, others) -> tuple:
        """`exprs` with the parameters from 1 on bound to `own` and then `others`, each a number, an expression or an exception
        that is raised where it is read."""
        def bind(values, first):
            def leaf(e):
                if not 0 <= (i := e.index - first) < len(values):
                    return None
                if isinstance(v := values[i], type) and issubclass(v, Exception):
                    raise v
                return v

            return leaf

        if others:
            key = len(own), *map(id, others)
            leaf, done, _ = self.shared.setdefault(key, (bind(others, len(own) + 1), {}, others))
            exprs = X.replace_leaves(exprs, leaf, done=done, fold=self.fold, params=True)
        return X.replace_leaves(exprs, bind(own, 1), fold=self.fold, params=True)


class _Inputs:
    """One clock per interval. A group's members share their captured reads."""

    def __init__(self, compiler, interval, site):
        self.compiler, self.interval, self.site, self.nodes = compiler, interval, site, []
        self.sources = {}  # id of a tracker -> the two values it holds
        self.clock, (self.progress, self.active) = self._pair(X.param(), 1.)
        self.held, self.walked, self.done, self.given = {}, {}, {}, Given()  # (by the ids of expressions)

    def _new_reads(self, exprs) -> list:
        """What `exprs` read, in turn, that no edit before them did."""
        out, stack = [], [*reversed(exprs)]
        while stack:
            if id(e := stack.pop()) in self.walked:
                continue
            self.walked[id(e)] = e
            if e.op in (X.Op.Read, X.Op.Time) and id(e) not in self.held:
                out.append(e)
            stack.extend(reversed(e.args))
        return out

    def _pair(self, a, b=0.):
        t = Tracker()
        t.site = self.site
        self.nodes.append(t)
        self.sources[id(t)] = a, b
        self.compiler._exprs(t.progress("value", lambda p, *_: (a, b), during=self.interval, site=self.site))
        return t, (t.read("value"), t.read("value", 1))

    def apply(self, expr, cur, given, live=False, keeps=()):
        """`expr` with its parameters bound to `given`; the edit of `cur` once the move begins. `live`: the inputs
        of `expr` stay live, as a binding's do."""
        if live:
            expr = X.replace_leaves(expr, lambda e: given[e.index - 1] if e.index else None, params=True)
            return tuple(X.where(self.active > 0., y, x) for x, y in zip(cur, expr, strict=True))
        # Only the input of the map stays live, and what the move `keeps`. Another argument supplied to a
        # move (e.g. an expression for the distance) holds its end value.
        kept = {id(e) for root in keeps for e in X.leaves(root)}
        inputs = self._new_reads(expr) if not kept else list({
            id(e): e for root in expr for e in X.leaves(root)
            if e.op in (X.Op.Read, X.Op.Time) and id(e) not in self.held and id(e) not in kept}.values())
        for i in range(0, len(inputs), 2):
            pair = inputs[i:i+2]
            self.held.update((id(e), read) for e, read in zip(pair, self._pair(*pair)[1], strict=False))

        def bind(e):
            if e.op == X.Op.Param:
                return None if e.index else self.progress
            return None if id(e) in kept else self.held.get(id(e))

        out = self.given(X.replace_leaves(expr, bind, done={} if kept else self.done), given[:len(cur)], given[len(cur):])
        return tuple(x if x is y else X.where(self.active > 0., y, x) for x, y in zip(cur, out, strict=True))


@dataclass(frozen=True)
class _Said:
    live: bool  # what the property goes by at the item follows something
    later: bool  # a line after the item gives it another binding
    sets: bool  # the item itself does


class Bindings:
    """What a property goes by at each moment, where a line after a play says that it is something else from there
    on (`animation.follows`). Until the first such line it goes by what it was made with."""

    def __init__(self, compiler):
        self.compiler, self.of = compiler, {}

    def say(self, item, node, prop, value) -> None:
        """`item`, which is being planned, gives `node`'s `prop` `value` to go by."""
        said = self.of.setdefault((id(node), prop), (node, []))[1]
        at = next((i for i, (x, _) in enumerate(said) if self.compiler.before(item, x)), len(said))
        said.insert(at, (item, _reads_live([v for v in value if isinstance(v, X.Expr)])))

    def at(self, node, prop, item):
        """What is said of `node`'s `prop` at `item`, or None where no line gives it a value to follow."""
        said = self.of.get((id(node), prop))
        if said is None:
            return None
        c, found, later = self.compiler, None, False
        if not any(live for _, live in said[1]) and not self._made_live(node, prop):
            return None
        for x, live in said[1]:
            if x is item:
                return _Said(live, False, True)
            if c.before(x, item):
                found = live
            elif c.before(item, x):
                later = True
            else:
                raise DiagnosticError(
                    "PROPERTY_CONFLICT", f"{_named(node)}'s {prop} is given another value to go by while "
                    f"{_called(item)} changes it, and nothing says which of the two is first. "
                    f"{c.put_in_order(item, x)}", *item.site[:2])
        live = self._made_live(node, prop) if found is None else found
        return _Said(live and not (prop == "value" and node.takes_over), later, False)  # a tracker's own assignments take over from its driver

    def _made_live(self, node, prop) -> bool:
        from .compile import resumes_binding

        return resumes_binding(node, prop)

    def check(self, now) -> None:
        """Refuses what changes a property by itself, in no edit of its binding, before a line gives it another
        one: it would hold over it."""
        c = self.compiler
        for (nid, prop), (node, said) in self.of.items():
            if (nid, prop) not in now:
                continue
            for clip in node.clips(prop):
                by = c.item_of.get(id(clip.interval))
                if clip.release or clip.additive or by is not None and all(c.before(x, by) for x, _ in said):
                    continue
                x = next((x for x, _ in said if by is None or not c.before(x, by)), said[0][0])
                raise DiagnosticError(
                    "MANIM_FORM_UNSUPPORTED", f"{x._method}(...) gives {_named(node)}'s {prop} a value to go by from this "
                    f"line on, and before it {_by(by)} holds that {prop} where it left it. Say what it follows before "
                    "the first play, or give a second object the value and show it here (`scene.replace(x, y)`)",
                    *x.site[:2])


def _named(node) -> str:
    from .compile import _name

    return _name(node)


def _by(item) -> str:
    return "an updater" if item is None else f"{_called(item)} at {item.site[0].rsplit('/', 1)[-1]}:{item.site[1]}"


class Maps:
    def __init__(self):
        self.offsets = []
        self.edits = {}  # id(interval) -> (interval, [(item, change, writer, fn)])
        self.of, self.left = {}, {}  # (id(node), property) -> its edits as they were written, and what some of them leave

    def record(self, compiler, c, interval, fn, mode="MAP"):
        """An edit of a binding: "MAP" moves what it finds, "KEEP" leaves the value it ends at, "SET" is another
        binding from there on."""
        writer = None if mode != "MAP" else next(iter(c.by), compiler.current)
        self.edits.setdefault(id(interval), (interval, []))[1].append((compiler.current, c, writer, fn, mode))
        self.of.setdefault((id(c.node), c.prop), []).append((compiler.current, c, writer, fn, mode))

    def took_off(self, compiler, node, prop, item) -> bool:
        """Whether the edits before `item` leave nothing of what `node`'s `prop` was to follow: a placement
        (`x.animate.move_to(point)`) takes it off that. It is numbers from there on, and what changes it lasts."""
        edits = [e for e in self.of.get((id(node), prop), ()) if compiler.before(e[0], item)]
        if not edits:
            return False
        key = id(node), prop, *(id(c) for _, c, *_ in edits)
        if key not in self.left:
            now = _components(node.base(prop))
            for _, c, writer, fn, mode in edits:
                if mode != "MAP":
                    now = tuple(map(X.lift, fn(1., *now)))
                    continue
                expr, inputs = Move(writer, c.chain, lambda n, p, now=now: now if n is node and p == prop else n.base(
                    p)).expression(c, fn, 1.)
                given = {i + 1: X.lift(_components(now if n is node and p == prop else n.base(p))[k])
                         for i, (n, p, k) in enumerate(inputs)}
                now = tuple(X.substitute(expr, given))
            self.left[key] = not _reads_live([v for v in map(_Sum().left, now) if isinstance(v, X.Expr)])
        return self.left[key]

    def leave_out(self, change, interval) -> tuple:
        """Takes off the record of `change` over `interval`."""
        edits = self.edits[id(interval)][1]
        out = edits.pop(next(i for i, x in enumerate(edits) if x[1] is change))
        if not edits:
            del self.edits[id(interval)]
        return out

    def over(self, change, interval, span, value) -> None:
        """Has the edit `change`, recorded over `interval`, run over `span` instead, as `value(p, current)` says it."""
        item, c, writer, _, mode = self.leave_out(change, interval)
        self.edits.setdefault(id(span), (span, []))[1].append((
            item, replace(c, value=value, finish=None), writer, lambda p, *cur: value(p, cur), mode))

    def apply(self, compiler):
        read = {}  # whose properties an expression reads, by its id
        now, clocks, held, sources = {}, set(), [], []  # each binding as the edits so far leave it; what holds their inputs, and of what

        def base(node, prop):
            if id(node) in clocks:
                return (1., 1.)
            return now[id(node), prop][1] if (id(node), prop) in now else node.base(prop)

        self._check_order(compiler)
        self._check_seen(compiler)
        core = compiler.core
        if core._constraints and any(iv.min == 0 and id(iv) in compiler.fixed_flicks and id(iv) not in compiler.brief
                                     for iv in core._intervals):
            compiler._frames(need=False)  # what starts at a cue can leave a step of about a frame none
        cuts = _Cuts(compiler)
        outlines, around, lent = {}, (), frozenset()  # and the changes of shape whose ends go by what they change
        if (shapes := compiler.__dict__.get("shapes")) is not None:
            outlines, around, lent = shapes.captured(), shapes.round, shapes.lent()
        for iv, edits, clips in self._in_order(compiler, cuts, around):
            moves, made = {}, []
            for _, c, writer, fn, mode in edits:
                n = getattr(type(c.node), c.prop).components
                if mode == "MAP":
                    if id(writer) not in moves:
                        moves[id(writer)] = Move(writer, c.chain, base, clocks, sources, compiler.held)
                    expr, inputs = moves[id(writer)].expression(c, fn, X.param())
                else:
                    inputs = [(c.node, c.prop, i) for i in range(n)]
                    expr = tuple(map(X.lift, fn(X.param(), *(X.param(i + 1) for i in range(n)))))
                    for e in expr:
                        if id(e) not in read:
                            read[id(e)] = e, {id(r.node) for r in _read_targets([e]) if r.channel == "property"}
                    if any(id(c.node) in read[id(e)][1] for e in expr):
                        expr = X.replace_leaves(expr, lambda e, node=c.node, its=inputs: Move._live_input(node, e, its))
                given = [X.lift(_components(base(n, p))[i]) for n, p, i in inputs]
                made.append((c.node, c.prop, tuple(map(X.lift, expr)), given, mode, c.keeps))
            if cuts.instant(iv) or id(iv) in around:
                live = {(id(c.node), c.prop) for x, es in self.edits.values()
                        if x is iv or cuts.follows(x, iv) for _, c, *_ in es}
                before = _Before(compiler, cuts, now, iv, live, lent)
                made = [(node, prop, before.expr(expr), *rest) for node, prop, expr, *rest in made]
                for _, clip in clips:
                    before.take(clip)
                for node, d in outlines.get(id(iv), ()):
                    before.capture(node, d)
                for node, clip in clips:
                    _compose(node, clip, cuts)
            if sets := {(id(node), prop) for node, prop, _, _, mode, _ in made if mode == "SET"}:
                self._keep_earlier(compiler, cuts, now, iv, sets, held)
            if edits:
                inputs = _Inputs(compiler, iv, edits[0][0].site)
                clocks.add(id(inputs.clock))
                held.append(inputs.nodes)
                sources.append((inputs.sources, edits[0][2]))
            done = set()
            for node, prop, expr, given, mode, keeps in made:
                n = getattr(type(node), prop).components
                found = tuple(given[:n])
                new = inputs.apply(expr, found, given, mode == "SET", keeps)
                if mode == "MAP" and (id(node), prop) in done:  # of what the last one found too: each adds what it changes
                    new = tuple(x if v is f else x + (v - f) for x, v, f in zip(now[id(node), prop][1], new, found, strict=True))
                done.add((id(node), prop))
                now[id(node), prop] = node, new
        compiler.bindings.check(now)
        for (_, prop), (node, cur) in now.items():
            setattr(node, prop, cur[0] if len(cur) == 1 else cur)
        # Returning accents ride the final binding, even when listed first.
        for node, clip, delta in self.offsets:
            if (id(node), "translation") in now:
                clip.expr = tuple(b + d for b, d in zip(node.base("translation"), delta, strict=True))

    def _keep_earlier(self, c, cuts, now, interval, sets, held) -> None:
        """What follows something from here on did not before, and may have had a part in what moved that one: what
        played before reads it as it was. An instant that moves what it reads (a layer by its own middle) reads it as that
        instant found it: a copy that takes the same step with it would have taken it already."""
        def found(iv, moved) -> _Before:
            out = _Before(c, cuts, now, iv, moved)
            out.earlier = bool(moved)
            return out

        def both(e, steps, known) -> bool:  # whether it takes what the instant's own steps move too
            if id(e) not in known:
                known[id(e)] = e, before._mover(e, live) is not None and any(
                    r.captured and before._moved(r, None) and steps._moved(r, None) for r in _read_targets([e]))
            return known[id(e)][1]

        before, live, own = found(interval, sets), {}, {}
        here = c.item_of[id(interval)]
        for node in [*_subtree(c.core.root), *(n for nodes in held for n in nodes)]:
            for clip in node.clips():
                by = c.item_of.get(id(clip.interval))
                if by is None or id(by) not in c.places or not c.before(by, here):
                    continue
                its = before
                if cuts.instant(clip.interval):
                    if (at := own.get(id(clip.interval))) is None:
                        at = own[id(clip.interval)] = found(clip.interval, {}), found(clip.interval, sets), {}
                    steps, finds, known = at
                    if any(both(e, steps, known) for e in _written(clip)):
                        its = finds
                its.take(clip)

    def _in_order(self, compiler, cuts, around=()) -> list:
        """`(interval, edits, clips)` in time: the live places edited over each interval, and the
        clips of an instant, each with its node. Of two at one frame an instant is first, else as
        listed; those that overlap move different bindings (`_check_order`)."""
        out = {k: (iv, edits, []) for k, (iv, edits) in self.edits.items()}
        solved = compiler.__dict__.get("_solved")  # None where the tree alone puts them in order
        if compiler.brief or around or (solved and any(a == b for a, b in solved.intervals)):
            tops = {id(n): n for n in (compiler.core.root, *compiler.moves.trackers)}
            # and what presence has yet to place (a new shape)
            for node in (*(n for n, _ in compiler.touched.values()), *compiler.carriers.nodes()):
                while node.parent is not None:
                    node = node.parent
                tops.setdefault(id(node), node)
            for node in (n for top in tops.values() for n in _subtree(top)):
                for c in node.clips():
                    if c.prop is not Node.visible and c.interval is not None \
                            and (id(c.interval) in around or cuts.instant(c.interval)):
                        out.setdefault(id(c.interval), (c.interval, [], []))[2].append((node, c))
        if len(out) < 2:
            return list(out.values())
        listed = {id(iv): i for i, iv in enumerate(compiler.core._intervals)}
        for one in {id(s): s for s in compiler.moves.instants.values()}.values():
            entries = [out.pop(k) for k in sorted(one & out.keys(), key=listed.get)]
            if entries:
                out[id(entries[0][0])] = entries[0][0], [e for x in entries for e in x[1]], [c for x in entries for c in x[2]]

        for k, (item, share) in compiler.turns.items():
            listed[k] = (-1 if item is None else listed[id(compiler.lens.interval(item))]) + share

        def when(entry):
            iv = entry[0]
            return *((solved and compiler._interval_frames(iv, solved)) or (0, 0)), listed[id(iv)]

        return sorted(out.values(), key=when)

    def _check_seen(self, compiler) -> None:
        """Refuses a move of a binding that an earlier clip covers: a clip that holds is drawn over what it says."""
        from .compile import _name

        for item, c, _, _, mode in (e for _, edits in self.edits.values() for e in edits):
            if c.prop != "translation" or mode != "MAP":
                continue
            for clip in _held_clips(c.node):
                earlier = compiler.item_of.get(id(clip.interval))
                if earlier is None or not compiler.before(item, earlier):
                    who, name = _called(earlier) if earlier else "an earlier clip", _name(c.node)
                    raise MoveRefused(
                        "MANIM_FORM_UNSUPPORTED",
                        f"{_called(item)} moves {name} by its middle, which swings as a value turns or sizes it, and "
                        f"{who} left {name} at a place that follows nothing. Write the earlier move with `.animate` "
                        "(`x.animate.shift(...)`), alone at its time, which keeps what the value does", *item.site[:2])

    def _check_order(self, compiler) -> None:
        """Refuses two edits of one binding that no time puts apart, but for those of a place, a turn or a size, which the
        moves have judged (`Moves._check_alone`). They are writers of the same property even though the engine sees clips
        of different trackers."""
        edits = [e for _, es in self.edits.values() for e in es]
        for node, prop in {(id(c.node), c.prop): (c.node, c.prop) for _, c, *_ in edits}.values():
            key, apart = (id(node), prop), True

            def order(a, b):
                nonlocal apart
                apart = apart and (compiler.before(a, b) or compiler.before(b, a))
                return -1 if compiler.before(a, b) else int(compiler.before(b, a))

            writers = sorted(compiler.absolute_writers[key], key=cmp_to_key(order))
            for i, b in enumerate(() if apart else writers):
                for a in writers[:i]:
                    if a is not b and not compiler.before(a, b) and not compiler.before(b, a) and not self._asked(
                            compiler, node, prop, a, b):
                        from palladion.paint.node import as_said

                        of, word = as_said(node, prop)
                        raise DiagnosticError(
                            "PROPERTY_CONFLICT", f"Two clips move {of.key or of.type_name}'s {word} at once, which "
                            f"follows a value. {compiler.put_in_order(a, b)}", *b.site[:2])

    @staticmethod
    def _asked(compiler, node, prop, a, b) -> bool:
        """Whether the moves have both `a`'s edit of `prop` and `b`'s, and so have asked what the one does to the other."""
        written = [w for w in compiler.moves.of.get(id(node), ()) if w.change.prop == prop]
        return all(any(w.item is x or x in w.change.by for w in written) for x in (a, b))
