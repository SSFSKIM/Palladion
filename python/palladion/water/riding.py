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
from palladion.mobject.membership import reachable
from palladion.mobject.values import is_expr

from . import wakes
from .afloat import Body

_asked = False  # whether anything floats yet: a copy of a thing that does is not told from here
EASE = 1.0  # seconds in which the waves take hold of what comes to float while the film runs


@dataclass(frozen=True, eq=False)
class Ride:
    """How a thing floats: on what, how large it is there, whether it is carried along, and since when (an item of the
    timeline; None: from the start). `wake`: how much it moves the water as it goes, 1 as much as it weighs, and `hull` what of it
    does."""

    water: object
    body: Body
    drifts: bool
    since: object = None
    wake: float = 1.0
    hull: wakes.Hull | None = None

    def __deepcopy__(self, memo) -> Ride:
        return self  # a copy of the thing floats on the same water


def _parts(thing) -> list:
    """The handles of `thing` that draw something."""
    return [m for m in thing.get_family() if m.node is not None and not isinstance(m.node, (Light, N.Tracker)) and
            (not m.node.children or not isinstance(m.node, N.Group))]


def _extent(m) -> tuple:
    """Of one part the least and the greatest of x, y and z: of what follows a value as it is when the film begins, None where that
    isn't known."""
    low, high = m.get_critical_point((-1.0, -1.0, -1.0)), m.get_critical_point((1.0, 1.0, 1.0))
    return [[wakes.at_start(v) for v in p] for p in (low, high)]


def body_of(thing, draught: float | None) -> Body:
    """How `thing` lies in still water, as its script has it at this line."""
    boxes = [_extent(m) for m in _parts(thing)]
    half = []
    for k in (0, 1):
        ends = [(a[k], b[k]) for a, b in boxes if a[k] is not None and b[k] is not None]
        half.append((max(b for _, b in ends) - min(a for a, _ in ends)) / 2 if ends else 0.0)
    if draught is None:
        draught = max([-a[2] for a, _ in boxes if a[2] is not None], default=0.0)
    return Body(tuple(half), max(float(draught), .02 * max(half), 0.0), 0.0)


def ride(thing, water, draught, drifts: bool, wake: float = 1.0) -> None:
    from palladion.mobject import at_line
    from palladion.mobject.handle import Mobject, is_view

    if is_view(thing):
        raise TypeError("x.always.float_on(water): it floats from that line on, no animation of it")
    if not hasattr(type(water), "_bears") and (isinstance(water, Mobject) or not callable(water)):
        raise TypeError(f"float_on({water!r}): what it floats on is a P.Sea, or a function f(x, y) that gives how high it is there")
    if isinstance(wake, bool) or is_expr(wake) or not isinstance(wake, (int, float, np.integer, np.floating)) or not 0 <= wake < math.inf:
        raise ValueError(f"float_on(wake={wake!r}): how much of a wake it makes: 0 none, 1 as much as such a thing does")
    since = None
    if (state := at_line.script()) is not None and state.holds(thing) is not None:
        from palladion.timeline.animation import Wait

        since = Wait(0)
        state._scene()._at_line(since)
    global _asked
    _asked = True
    thing.__dict__["_rides"] = Ride(water, body_of(thing, draught), bool(drifts), since, float(wake), wakes.hull_of(_parts(thing), _extent))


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
        h = max(half[k], .02)
        (a, b) = (shaped(formula, x + s * h * (k == 0), y + s * h * (k == 1)) for s in (1, -1))
        out.append((a[2] - b[2]) / X.maximum(2 * h + a[k] - b[k], .2 * h))
    return tuple(out)


class _Formula:
    """A function f(x, y) as water."""

    def __init__(self, formula: Callable):
        self.formula = formula

    def _bears(self, x, y, body: Body, drifts: bool, seconds) -> tuple:
        return (*shaped(self.formula, x, y), *slopes_of(self.formula, x, y, body.half))


def settle(scene) -> None:
    """Puts what floats on its waves (`timeline.whole`)."""
    if not _asked:
        return
    for h in reachable([*scene._handles, *scene._timeline_handles()]):
        if (how := h.__dict__.get("_rides")) is not None:
            _carry(h, how)


def goers(water, things) -> dict:
    """Of `things` those that float on `water` and make waves, by their ids."""
    out = {}
    for h in things:
        how = h.__dict__.get("_rides")
        if how is not None and how.water is water and how.wake > 0 and how.hull is not None and h.node is not None:
            out[id(h)] = how
    return out


def _tops(thing) -> list:
    """The nodes that hold all of `thing`, each under what isn't its."""
    nodes = [m.node for m in thing.get_family() if m.node is not None and not isinstance(m.node, N.Tracker)]
    own, out = {id(n) for n in nodes}, {}
    for n in nodes:
        while n.parent is not None and id(n.parent) in own:
            n = n.parent
        out.setdefault(id(n), n)
    return list(out.values())


def _across(m) -> float:
    """How much of the water one part covers, -1 where that isn't known."""
    a, b = _extent(m)
    return -1.0 if None in (*a[:2], *b[:2]) else (b[0] - a[0]) * (b[1] - a[1])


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

    hull = max(parts, key=_across).node
    box = [X.read(N.ReadTarget(hull, "points_box", 0, k, False, waves)) for k in (0, 1, 3, 4)]
    x, y = .5 * (box[0] + box[2]), .5 * (box[1] + box[3])
    seconds = X.time() if how.since is None else X.maximum(X.time(since=how.since), 0.0)
    water = how.water if hasattr(type(how.water), "_bears") else _Formula(how.water)
    if (goer := getattr(water, "_goers", {}).get(id(thing))) is not None:
        # The waves carry all of it alike, so how deep it lies is how deep its script has put it in still water.
        deep = how.body.draught + goer.hull.low - X.read(N.ReadTarget(hull, "points_box", 0, 2, False, waves))
        goer.says(*water._passed(x, y, how.body, how.drifts, seconds), deep, *wakes.facing(goer.hull, hull, waves))
    along, across, up, lean_x, lean_y = water._bears(x, y, how.body, how.drifts, seconds)
    if not how.drifts:
        along = across = 0.0
    if how.since is not None:
        s = X.minimum(seconds / EASE, 1.0)
        s = s * s * (3.0 - 2.0 * s)
        along, across, up, lean_x, lean_y = (v * s for v in (along, across, up, lean_x, lean_y))
    # turned about y, then about x, both about the place where the thing meets still water
    a, b = -.5 * X.arctan(lean_x), .5 * X.arctan(lean_y)
    sa, ca, sb, cb = X.sin(a), X.cos(a), X.sin(b), X.cos(b)
    waves.rotation = (sb * ca, cb * sa, sb * sa, cb * ca)
    cos_a, sin_a, cos_b, sin_b = ca * ca - sa * sa, 2 * sa * ca, cb * cb - sb * sb, 2 * sb * cb
    waves.translation = (x + along - x * cos_a, y + across - y * cos_b - x * sin_a * sin_b, up - y * sin_b + x * sin_a * cos_b)
