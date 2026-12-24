"""An edit of a group in which one part follows another: a label kept beside a term by `always`.

What follows a part that the edit moves goes along by itself; moved once more it would stand away from it. So it is left
to what it follows, on the axes where it does, and a turn or a size that is its own it takes in its place, about its
middle. A move played does the same (`timeline/mapped.py`), and what goes along by itself is found in the same way: from
the expressions, on numbers.

Where the group stands, to be sized about its middle or put somewhere, is read with that part where its author put it:
numbers, or what follows something outside the group (`standing`)."""

from __future__ import annotations

from functools import partial
from types import SimpleNamespace

import numpy as np

from palladion import expr as X

from .frame import Turned, _is, add, along_axes, is_live, less, mul
from .values import fold, is_expr, pack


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
    a shift, or by the matrix `L`."""

    def __init__(self, carriers: list, moved=(), L=None):
        self.L, self.found = L, {}
        if len(carriers) + len(moved) < 2 or not any(_reads_another(m) for m in carriers):
            return
        from palladion.timeline.mapped import _Moved

        along = None if L is None else along_axes(L)
        props = ["translation"]
        if L is not None:
            turns = isinstance(L, Turned) or L.dtype != object and np.allclose(L @ L.T, np.identity(3))
            props += [] if turns else ["scale"]
            props += [] if along is not None else ["angle"]
        same = [_is(k, 1.0) for k in along or ()]  # a stretch upwards leaves how wide and how far to the right a thing is
        moves = {id(m.node): (m.node, {p: _away(same if p != "angle" and _upright(m.node) else ()) for p in props})
                 for m in (*carriers, *moved)}
        tries = [_Moved(moves, lambda node, name: node.current(name), lambda r: [r.node], (), seed) for seed in range(2)]
        for m in carriers:
            if _reads_another(m):
                goes = {p: _goes_along(m.node, p, tries) for p in props}
                if any(v.any() for v in goes.values()):
                    self.found[id(m)] = goes

    def shift(self, m, v):
        """What of the shift by `v`, in the coordinates `m` stands in, is left for `m`."""
        goes = self.found.get(id(m))
        return v if goes is None else pack(np.array([0.0 if g else x for g, x in zip(goes["translation"], v)], dtype=object))

    def edit(self, m, func, about) -> tuple:
        """`(func, L, about, shift)`: the edit of `m`, in the scene's coordinates, or a shift instead."""
        goes, L = self.found.get(id(m)), self.L
        if goes is None:
            return func, L, about, None
        with_it = goes["translation"]
        if any(with_it[j] and not with_it[i] and not _is(L[i, j], 0.0) for i in range(3) for j in range(3)):
            names = [" and ".join(n for n, g in zip("xyz", with_it) if g == side) for side in (True, False)]
            raise NotImplementedError(
                f"{m!r} is turned in one group with an object it follows: its {names[0]} follows that object, which the turn "
                f"moves already, and its {names[1]} does not, so the turn cannot be made of the two. Turn the group without "
                "it, or let it follow in every direction (`label.always.next_to(dot)`)")
        middle = _middle(m)
        own = [p for p in ("scale", "angle") if p in goes]
        if own and all(goes[p].any() for p in own):  # as large, or turned, as what it follows
            v = [0.0 if g else add(less(p, x), _dot(L[i], [less(x, p) for x, p in zip(middle, about)]))
                 for i, (g, p, x) in enumerate(zip(with_it, about, middle))]
            return None, None, None, pack(np.array(v, dtype=object))
        return func, L, pack(np.array([x if g else p for g, x, p in zip(with_it, middle, about)], dtype=object)), None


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
    for prop in ("translation", "scale", "angle", "rotation"):
        v = node.current(prop)
        out += [x for x in (v if isinstance(v, tuple) else (v,)) if is_expr(x)]
    return out


def _reads_another(m) -> bool:
    from palladion.core.nodes import Tracker
    from palladion.timeline.presence import _read_targets

    if m.node.is_unplaced():
        return False
    exprs = _exprs(m.node)
    return bool(exprs) and any(r.node is not m.node and not (isinstance(r.node, Tracker) and not is_expr(r.node.current("value")))
                               for r in _read_targets(exprs))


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
