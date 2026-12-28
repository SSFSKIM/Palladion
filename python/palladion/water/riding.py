"""What rides on moving water, or on any surface that is a formula of its place.

A thing that floats is what its script makes of it, placed, turned and moved as on still water, and the waves carry the
whole of that. So the waves are a node of their own above the thing's, put into the tree when all else of the scene is
settled: every edit and animation of the thing stays what it is, and whatever reads where it is reads it with the waves."""

from __future__ import annotations

import math
from collections.abc import Callable
from dataclasses import dataclass

import numpy as np

from palladion import expr as X
from palladion.core import Light
from palladion.core import nodes as N
from palladion.core.tables import Copies as CopiesNode
from palladion.mobject.membership import reachable
from palladion.mobject.values import is_expr

from .afloat import Body

_asked = False  # whether anything floats yet: a copy of a thing that does is not told from here
EASE = 1.0  # seconds in which the waves take hold of what comes to float while the film runs


@dataclass(frozen=True, eq=False)
class Ride:
    """How a thing floats: on what, how large it is there, whether it is carried along, and since when (an item of the
    timeline; None: from the start)."""

    water: object
    body: Body
    drifts: bool
    since: object = None

    def __deepcopy__(self, memo) -> Ride:
        return self  # a copy of the thing floats on the same water


def _parts(thing) -> list:
    """The handles of `thing` that draw something."""
    return [m for m in thing.get_family() if m.node is not None and not isinstance(m.node, (Light, N.Tracker)) and
            (not m.node.children or not isinstance(m.node, N.Group))]


def _extent(m) -> tuple:
    """Of one part the least and the greatest of x, y and z, None where that follows a value."""
    low, high = m.get_critical_point((-1.0, -1.0, -1.0)), m.get_critical_point((1.0, 1.0, 1.0))
    return [[None if is_expr(v) or not math.isfinite(v) else float(v) for v in p] for p in (low, high)]


def body_of(thing, draught: float | None) -> Body:
    """How `thing` lies in still water, as its script has it at this line."""
    return _body([_extent(m) for m in _parts(thing)], draught)


def _body(boxes: list, draught: float | None) -> Body:
    half = []
    for k in (0, 1):
        ends = [(a[k], b[k]) for a, b in boxes if a[k] is not None and b[k] is not None]
        half.append((max(b for _, b in ends) - min(a for a, _ in ends)) / 2 if ends else 0.0)
    if draught is None:
        draught = max([-a[2] for a, _ in boxes if a[2] is not None], default=0.0)
    return Body(tuple(half), max(float(draught), .02 * max(half), 0.0), 0.0)


def ride(thing, water, draught, drifts: bool) -> None:
    from palladion.mobject import at_line
    from palladion.mobject.handle import Mobject, is_view
    from palladion.three_d.copies import Copies

    if is_view(thing):
        raise TypeError("x.always.float_on(water): it floats from that line on, no animation of it")
    if not hasattr(type(water), "_bears") and (isinstance(water, Mobject) or not callable(water)):
        raise TypeError(f"float_on({water!r}): what it floats on is a P.Sea, or a function f(x, y) that gives how high it is there")
    since = None
    if (state := at_line.script()) is not None and state.holds(thing) is not None:
        from palladion.timeline.animation import Wait

        since = Wait(0)
        state._scene()._at_line(since)
    global _asked
    _asked = True
    if isinstance(thing, Copies):
        if thing._of_points:
            raise TypeError("copies.always.float_on(water): points of light are drawn one by one and not by a table; float each, or say their place by a formula")
        if draught is not None:
            raise TypeError("copies.always.float_on(water, draught=...): copies follow the water at once, however deep they lie; one heavy thing floats by itself")
        body = _body([_extent(m) for one in thing._submobjects for m in _parts(one)], None)
    else:
        body = body_of(thing, draught)
    thing.__dict__["_rides"] = Ride(water, body, bool(drifts), since)


def shaped(formula: Callable, x, y) -> tuple:
    """What a formula of the place gives there: how far it moves the water along x, along y and up."""
    got = formula(x, y)
    got = tuple(got) if isinstance(got, (tuple, list, np.ndarray)) else (0.0, 0.0, got)
    if len(got) != 3:
        raise ValueError("f(x, y) gives a height, or (dx, dy, dz)")
    return got


def slopes_of(formula: Callable, x, y, half: tuple) -> tuple:
    """How what `formula` gives leans under a body of these half sides: along x and along y, from its one end to its other."""
    out = []
    for k in (0, 1):
        h = X.maximum(half[k], .02) if is_expr(half[k]) else max(half[k], .02)
        (a, b) = (shaped(formula, x + (s * h if k == 0 else 0.0), y + (s * h if k == 1 else 0.0)) for s in (1, -1))
        out.append((a[2] - b[2]) / X.maximum(2 * h + a[k] - b[k], .2 * h))
    return tuple(out)


class _Formula:
    """A function f(x, y) as water."""

    def __init__(self, formula: Callable):
        self.formula = formula

    def _bears(self, x, y, body: Body, drifts: bool, seconds) -> tuple:
        return (*shaped(self.formula, x, y), *slopes_of(self.formula, x, y, body.half))

    def _bears_rows(self, x, y, across, least: float, drifts: bool, seconds) -> tuple:
        return (*shaped(self.formula, x, y), *slopes_of(self.formula, x, y, (.5 * across,) * 2))


def settle(scene) -> None:
    """Puts what floats on its waves (`timeline.whole`)."""
    if not _asked:
        return
    for h in reachable([*scene._handles, *scene._timeline_handles()]):
        if (how := h.__dict__.get("_rides")) is not None:
            (_carry_rows if isinstance(h.node, CopiesNode) else _carry)(h, how)


def _tops(thing) -> list:
    """The nodes that hold all of `thing`, each under what isn't its."""
    nodes = [m.node for m in thing.get_family() if m.node is not None and not isinstance(m.node, N.Tracker)]
    own, out = {id(n) for n in nodes}, {}
    for n in nodes:
        while n.parent is not None and id(n.parent) in own:
            n = n.parent
        out.setdefault(id(n), n)
    return list(out.values())


def _begun(how: Ride, seconds, waves: tuple) -> tuple:
    """How much of the waves there is `seconds` after the thing came to float."""
    if how.since is None:
        return waves
    s = X.minimum(seconds / EASE, 1.0)
    s = s * s * (3.0 - 2.0 * s)
    return tuple(v * s for v in waves)


def _carry_rows(copies, how: Ride) -> None:
    """Many things, the rows of a table: where each stands and how it is turned become formulas of its row, which the card works out,
    where it reads the water too."""
    node, table = copies.node, copies.rows.table
    if node.parent is None:
        return
    widths = {c.name: c for c in table.columns}

    def of(what: str, otherwise: tuple) -> list:
        name = node.by[what]
        return list(otherwise) if name is None else [table.cell(name, k) for k in range(widths[name].width)]

    place, turn, size = of("place", (0.0, 0.0, 0.0)), of("turn", (0.0, 0.0, 0.0, 1.0)), of("size", (1.0,))
    M = [[node.read_world(4 * k + j) for k in range(4)] for j in range(3)]  # rows of it
    scale = X.sqrt(sum(M[j][0] * M[j][0] for j in range(3)))
    x, y, z = (sum((M[j][k] * place[k] for k in range(3)), M[j][3]) for j in range(3))
    wide = 2 * max(*how.body.half, .01)
    across = wide * scale * (size[0] if len(size) == 1 else X.maximum(size[0], size[1]))
    sizes = None if node.by["size"] is None else widths[node.by["size"]].values
    least = wide * (1.0 if node.by["size"] is None else 0.0 if sizes is None else float(np.abs(sizes[:, :2]).min()))
    seconds = X.time() if how.since is None else X.maximum(X.time(since=how.since), 0.0)
    water = how.water if hasattr(type(how.water), "_bears") else _Formula(how.water)
    dx, dy, up, lean_x, lean_y = water._bears_rows(x, y, across, least, how.drifts, seconds)
    if not how.drifts:
        dx = dy = 0.0
    dx, dy, up, lean_x, lean_y = _begun(how, seconds, (dx, dy, up, lean_x, lean_y))
    # Turned about y, then about x, both about the place where it meets still water: (0, 0, z) goes to (sin a, -cos a sin b, cos a cos b) z.
    a, b = -.5 * X.arctan(lean_x), .5 * X.arctan(lean_y)
    sa, ca, sb, cb = X.sin(a), X.cos(a), X.sin(b), X.cos(b)
    sin_a, cos_a, sin_b, cos_b = 2 * sa * ca, ca * ca - sa * sa, 2 * sb * cb, cb * cb - sb * sb
    to = [v - M[j][3] for j, v in enumerate((x + dx + z * sin_a, y + dy - z * cos_a * sin_b, up + z * cos_a * cos_b))]
    v, w = (sb * ca, cb * sa, sb * sa), cb * ca

    def into(p) -> list:
        """A direction of the scene in the copies' own space, times their scale."""
        return [sum(M[j][k] * p[j] for j in range(3)) for k in range(3)]

    (qx, qy, qz), (px, py, pz, pw) = [c / scale for c in into(v)], turn
    table.formula("place afloat", [c / (scale * scale) for c in into(to)], "place")
    table.formula("turn afloat", (w * px + qx * pw + qy * pz - qz * py, w * py - qx * pz + qy * pw + qz * px, w * pz + qx * py - qy * px + qz * pw,
                                  w * pw - qx * px - qy * py - qz * pz), "turn")
    node.by = {**node.by, "place": "place afloat", "turn": "turn afloat"}


def carried(how: Ride, at: list, size: float) -> list:
    """Where a copy that would stand at `at` on still water is, for who reads one of them: worked out on the processor."""
    x, y, z = at
    seconds = X.time() if how.since is None else X.maximum(X.time(since=how.since), 0.0)
    water = how.water if hasattr(type(how.water), "_bears") else _Formula(how.water)
    dx, dy, up, *lean = _begun(how, seconds, water._bears(x, y, Body(tuple(h * size for h in how.body.half)), how.drifts, seconds))
    a, b = -X.arctan(lean[0]), X.arctan(lean[1])
    if not how.drifts:
        dx = dy = 0.0
    return [x + dx + z * X.sin(a), y + dy - z * X.cos(a) * X.sin(b), up + z * X.cos(a) * X.cos(b)]


def _carry(thing, how: Ride) -> None:
    tops, parts = [n for n in _tops(thing) if n.parent is not None], _parts(thing)
    if not tops or not parts:
        return
    parent = tops[0].parent
    tops = [n for n in tops if n.parent is parent]
    held = {id(n) for n in tops}
    waves = N.Group(type_name="Afloat")
    waves.site = tops[0].site  # what is said of it is said of the author's line
    at = next(i for i, c in enumerate(parent.children) if id(c) in held)
    parent.children = [c for c in parent.children if id(c) not in held]
    for n in tops:
        n.parent = None
        waves.add(n)
    parent.add(waves)
    parent.children.insert(at, parent.children.pop())

    def size(m) -> float:
        a, b = _extent(m)
        return -1.0 if None in (*a[:2], *b[:2]) else (b[0] - a[0]) * (b[1] - a[1])

    hull = max(parts, key=size).node
    box = [X.read(N.ReadTarget(hull, "points_box", 0, k, False, waves)) for k in (0, 1, 3, 4)]
    x, y = .5 * (box[0] + box[2]), .5 * (box[1] + box[3])
    seconds = X.time() if how.since is None else X.maximum(X.time(since=how.since), 0.0)
    water = how.water if hasattr(type(how.water), "_bears") else _Formula(how.water)
    along, across, up, lean_x, lean_y = water._bears(x, y, how.body, how.drifts, seconds)
    if not how.drifts:
        along = across = 0.0
    along, across, up, lean_x, lean_y = _begun(how, seconds, (along, across, up, lean_x, lean_y))
    # turned about y, then about x, both about the place where the thing meets still water
    a, b = -.5 * X.arctan(lean_x), .5 * X.arctan(lean_y)
    sa, ca, sb, cb = X.sin(a), X.cos(a), X.sin(b), X.cos(b)
    waves.rotation = (sb * ca, cb * sa, sb * sa, cb * ca)
    cos_a, sin_a, cos_b, sin_b = ca * ca - sa * sa, 2 * sa * ca, cb * cb - sb * sb, 2 * sb * cb
    waves.translation = (x + along - x * cos_a, y + across - y * cos_b - x * sin_a * sin_b, up - y * sin_b + x * sin_a * cos_b)
