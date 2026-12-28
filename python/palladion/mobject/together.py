"""An edit of a group in which one part follows another: a label kept beside a term by `always`.

What follows a part that the edit moves goes along by itself; moved once more it would stand away from it. So it is left
to what it follows, on the axes where it does, and a turn or a size that is its own it takes in its place, about its
middle. A move played does the same (`timeline/mapped.py`), and what goes along by itself is found in the same way: from
the expressions, on numbers.

Where the group stands, to be sized about its middle or put somewhere, is read with that part where its author put it:
numbers, or what follows something outside the group (`standing`)."""

from __future__ import annotations

import itertools
from functools import partial
from types import SimpleNamespace

import numpy as np

from palladion import expr as X
from palladion.core import PLACING

from .frame import Turned, _is, add, along_axes, is_live, less, mul
from .making_order import SEQ
from .membership import HELD
from .values import fold, is_expr, pack


_SAID = itertools.count(1)
LED = "_palladion_led"  # of a node: `(when, what `follows` noted of what it draws)`, for the lines after a play too


def noted(node, said) -> None:
    """Keeps on `node` itself what `follows` noted of what it draws, with its place in the order of the script's lines."""
    when = next(SEQ)
    setattr(node, LED, (*getattr(node, LED, ()), *((when, x) for x in said)))


def follows(h, members) -> None:
    """Notes on each of `members`, what draws `h`, that a value places it from here on: 0 where that was said of the member
    itself, else a number that `h`, a group, has too (`timeline.led`)."""
    said = next(_SAID) if h.node is None else 0
    for x in {id(x): x for x in (*members, *([h] if said else ()))}.values():
        vars(x)["_follows"] = (*vars(x).get("_follows", ()), said)
        if x.node is not None:
            noted(x.node, (said,))


def _away(same=()) -> SimpleNamespace:
    """A change of every component by some amount, but for those that stay the `same`."""
    return SimpleNamespace(value=lambda p, cur: tuple(v if any(same[i:i + 1]) else v + 1.0 for i, v in enumerate(cur)))


def standing(mob, values) -> np.ndarray:
    """`values`, read of `mob`, with what they read of its own parts worked out."""
    values = np.asarray(values)
    if values.dtype != object or not is_live(*values.flat):
        return values
    from .membership import reachable

    parts = {}
    for h in reachable([mob]):  # without declaring the glyphs of an equation
        if h.node is not None:
            parts.setdefault(id(h.node), h)
    if len(parts) < 2:
        return values

    def worked_out(e, within=frozenset()):
        r = e.owner if e.op == X.Op.Read else None
        if r is None or r.captured or r.frame is not None or id(r.node) not in parts or r in within:
            return None
        if r.channel == "property":
            v = r.node.current(r.node.property_names()[r.property])
            v = v[r.component] if isinstance(v, tuple) else v
        elif r.channel in ("anchor_box", "points_box"):
            from .plain_reads import _box_component

            v = _box_component(parts[id(r.node)], r.channel, r.component)
        else:
            return None
        return X.replace_leaves((v,), partial(worked_out, within=within | {r}))[0] if is_expr(v) else v

    out = X.replace_leaves(list(values.reshape(-1)), worked_out)
    return pack(np.array([fold(v) for v in out], dtype=object).reshape(values.shape))


class Followers:
    """What of `carriers`, the parts of one object that an edit reaches, follows others of them, `moved` with them:
    a shift by `v`, or by the matrix `L`."""

    def __init__(self, carriers: list, moved=(), L=None, v=None, about=None):
        self.L, self.found, self.drawn = L, {}, {}  # (`drawn`: whose outline is drawn from the others)
        self.held = {}  # what is left of the edit for what goes along with another as a thing in a hand does (`rig.together`)
        if HELD[0] and len(carriers) + len(moved) > 1:
            from palladion.rig.together import edited

            self.held = edited([*carriers, *moved], np.identity(3) if L is None else L, (0.0, 0.0, 0.0) if about is None else about)
        if len(carriers) + len(moved) < 2 or not any(_reads_another(m) or _drawn_from_another(m.node) for m in carriers):
            return
        from palladion.timeline.mapped import Along, _Moved

        along = None if L is None else along_axes(L)
        props = ["translation"]
        if L is not None:
            turns = isinstance(L, Turned) or L.dtype != object and np.allclose(L @ L.T, np.identity(3))
            props += [] if turns else ["scale"]
            props += [] if along is not None else ["angle"]
        same = [_is(k, 1.0) for k in along or ()]  # a stretch upwards leaves how wide and how far to the right a thing is
        moves = {id(m.node): (m.node, {p: _away(same if p != "angle" and _upright(m.node) else ()) for p in props})
                 for m in (*carriers, *moved)}
        acts = [not (_is(x, 0.0) if L is None else k) for x, k in zip((1.0,) * 3 if v is None else v, same or (False,) * 3)]
        ids = {id(m) for m in (*carriers, *moved)}

        def current(node, name):
            if (goes := node.__dict__.get("goes_with")) is not None and (line := goes(ids)) is not None:
                return line  # where one of what flows along a line is, whose points this moves
            return node.current(name)

        goes_along = Along(moves, current)
        tries = [_Moved(moves, current, (), seed) for seed in range(2)]
        for m in carriers:
            if _reads_another(m):
                goes = {p: _goes_along(m.node, p, tries) for p in props}
                if any(v.any() for v in goes.values()):
                    self.found[id(m)] = goes
            if _drawn_from_another(m.node):
                drawn = goes_along.left_alone(m.node, acts, sizes="scale" in props, turns="angle" in props)
                if drawn is not None:
                    self.drawn[id(m)] = self._checked(m, drawn)

    def _checked(self, m, drawn):
        """`drawn` (`mapped.Along`), where the edit can be made of what goes along and what does not."""
        from palladion.timeline.mapped import ITS_PLACE, drawn_partly

        why = drawn if isinstance(drawn, str) and drawn is not ITS_PLACE else None
        if why is None and drawn is not ITS_PLACE and not drawn[:2].all() and self.L is not None and along_axes(self.L) is None:
            why = "follows, on one axis,"
        if why is not None:
            raise NotImplementedError(drawn_partly(repr(m), why))
        return drawn

    def shift(self, m, v):
        """What of the shift by `v`, in the coordinates `m` stands in, is left for `m`."""
        from palladion.timeline.mapped import ITS_PLACE

        if id(m) in self.held:
            return np.zeros(3)
        goes = self.drawn.get(id(m))
        if (goes is None or goes is ITS_PLACE) and (found := self.found.get(id(m))) is not None:
            goes = found["translation"]
        return v if goes is None or goes is ITS_PLACE else pack(
            np.array([0.0 if g else x for g, x in zip(goes, v)], dtype=object))

    def edit(self, m, func, about) -> tuple:
        """`(func, L, about, shift)`: the edit of `m`, in the scene's coordinates, or a shift instead."""
        from palladion.timeline.mapped import ITS_PLACE

        if (left := self.held.get(id(m))) is not None:
            A, at = left
            return lambda points: points @ np.asarray(A, float).T, np.asarray(A), pack(np.array(at, dtype=object)), None
        goes, L = self.found.get(id(m)), self.L
        if (drawn := self.drawn.get(id(m))) is ITS_PLACE:
            return None, None, None, self._middle_moves(m, about, goes and goes["translation"])
        if drawn is not None:
            if drawn[:2].all():
                return None, None, None, np.zeros(3)
            L = np.array([[float(i == j) if drawn[i] else L[i, j] for j in range(3)] for i in range(3)], dtype=L.dtype)
            return lambda points: points @ L.T, L, pack(np.array([0.0 if g else x for g, x in zip(drawn, about)], dtype=object)), None
        if goes is None:
            return func, L, about, None
        with_it = goes["translation"]
        if any(with_it[j] and not with_it[i] and not _is(L[i, j], 0.0) for i in range(3) for j in range(3)):
            names = [" and ".join(n for n, g in zip("xyz", with_it) if g == side) for side in (True, False)]
            raise NotImplementedError(
                f"{m!r} is turned in one group with an object it follows: its {names[0]} follows that object, which the turn "
                f"moves already, and its {names[1]} does not, so the turn cannot be made of the two. Turn the group without "
                "it, or let it follow in every direction (`label.always.next_to(dot)`)")
        own = [p for p in ("scale", "angle") if p in goes]
        if own and all(goes[p].any() for p in own):  # as large, or turned, as what it follows
            return None, None, None, self._middle_moves(m, about, with_it)
        return func, L, pack(np.array([x if g else p for g, x, p in zip(with_it, _middle(m), about)], dtype=object)), None

    def _middle_moves(self, m, about, with_it):
        """How far the edit moves the middle of `m`, but on the axes where that goes along by itself."""
        middle, with_it = _middle(m), (False,) * 3 if with_it is None else with_it
        v = [0.0 if g else add(less(p, x), _dot(self.L[i], [less(x, p) for x, p in zip(middle, about)]))
             for i, (g, p, x) in enumerate(zip(with_it, about, middle))]
        return pack(np.array(v, dtype=object))


def _upright(node) -> bool:
    """Whether its axes are the scene's."""
    while node is not None:
        if any(is_expr(v) or v for p in ("rotation", "skew") for v in node.current(p)[:3]) or is_expr(a := node.current("angle")) or a:
            return False
        node = node.parent
    return True


def _dot(row, v):
    total = 0.0
    for a, b in zip(row, v, strict=True):
        total = add(total, mul(a, b))
    return total


def _exprs(node) -> list:
    out = []
    for prop in PLACING:
        v = node.current(prop)
        out += [x for x in (v if isinstance(v, tuple) else (v,)) if is_expr(x)]
    return out


def _reads_another(m) -> bool:
    from palladion.core.nodes import Tracker
    from palladion.timeline.presence import _read_targets

    if m.node.is_unplaced():
        return False
    exprs = _exprs(m.node)
    return bool(exprs) and any(r.node is not m.node and (not isinstance(r.node, Tracker) or "goes_with" in r.node.__dict__) for r in _read_targets(exprs))


def _drawn_from_another(node) -> bool:
    from palladion.core.nodes import Tracker
    from palladion.timeline.mapped import _outline_of
    from palladion.timeline.presence import _read_targets

    return any(r.node is not node and (not isinstance(r.node, Tracker) or "goes_with" in r.node.__dict__) for r in _read_targets(
        [e for e in _outline_of(node) if is_expr(e)]))


def _goes_along(node, prop, tries) -> np.ndarray:
    from palladion.timeline.mapped import _apart

    base = node.current(prop)
    base = base if isinstance(base, tuple) else (base,)
    out = np.zeros(len(base), dtype=bool)
    if is_live(*base):
        for t in tries:
            out |= _apart(*t.both(base, but=node))
    return out


def _middle(m) -> list:
    """The middle of what `m` itself draws, in the scene's coordinates."""
    from .placement import _extremum

    groups = m._placed_groups(True)
    return [_extremum(groups, d, 0).value() for d in range(3)]
