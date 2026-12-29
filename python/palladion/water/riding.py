"""What rides on moving water, or on any surface that is a formula of its place.

A thing that floats is what its script makes of it, placed, turned and moved as on still water, and the waves carry the
whole of that. So the waves are a node of their own above the thing's, put into the tree when all else of the scene is
settled: every edit and animation of the thing stays what it is, and whatever reads where it is reads it with the waves."""

from __future__ import annotations

import math
import weakref
from collections.abc import Callable
from dataclasses import dataclass

import numpy as np

from palladion import expr as X
from palladion.core import Light
from palladion.core import nodes as N
from palladion.core.tables import Copies as CopiesNode
from palladion.mobject.membership import reachable
from palladion.mobject.values import is_expr

from . import wakes
from .afloat import Body

_asked = False  # whether anything floats yet: a copy of a thing that does is not told from here
_told = weakref.WeakKeyDictionary()  # what is asked of one copy afloat: by the tracker that has it, what works it out and which number of that it is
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
    return _body([_extent(m) for m in _parts(thing)], draught)


def _body(boxes: list, draught: float | None) -> Body:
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
    from palladion.three_d.copies import Copies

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
    if isinstance(thing, Copies):
        if thing._of_points:
            raise TypeError("copies.always.float_on(water): points of light are drawn one by one and not by a table; float each, or say their place by a formula")
        if draught is not None:
            raise TypeError("copies.always.float_on(water, draught=...): copies follow the water at once, however deep they lie; one heavy thing floats by itself")
        hull = None  # what thousands leave in the water isn't worked out
        body = _body([_extent(m) for one in thing._submobjects for m in _parts(one)], 0.0)
    else:
        body, hull = body_of(thing, draught), wakes.hull_of(_parts(thing), _extent)
    thing.__dict__["_rides"] = Ride(water, body, bool(drifts), since, float(wake), hull)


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

    def _bears_rows(self, x, y, across, drifts: bool, seconds) -> tuple:
        return (*shaped(self.formula, x, y), *slopes_of(self.formula, x, y, (.5 * across,) * 2))


def _afloat(scene) -> list:
    return [(h, how) for h in reachable([*scene._handles, *scene._timeline_handles()]) if (how := h.__dict__.get("_rides")) is not None]


def place(scene) -> None:
    """Copies that float are placed by formulas before the timeline is compiled, which brings to the scene what those read
    (`timeline.whole`). `taken_away` puts back what a script has said."""
    if not _asked:
        return
    said = scene.__dict__["_as_afloat"] = []
    for h, how in _afloat(scene):
        if isinstance(h.node, CopiesNode):
            node, table = h.node, h.rows.table
            said += [(node, "by", node.by), (table, "columns", table.columns)]
            _carry_rows(h, how)
    for node, (ask, k) in list(_told.items()):
        said.append((node, "value", node.value))
        node.value = ask.answered()[k], 0.0  # a tracker's number has two parts


def taken_away(scene) -> None:
    for node, name, was in reversed(scene.__dict__.pop("_as_afloat", ())):
        setattr(node, name, was)
    for ask, _ in _told.values():
        ask.answer = None


def settle(scene) -> None:
    """Puts what floats on its waves (`timeline.whole`)."""
    if not _asked:
        return
    for h, how in _afloat(scene):
        if not isinstance(h.node, CopiesNode):
            _carry(h, how)


def goers(water, things, scene) -> dict:
    """Of `things` those that float on `water` and make waves, by their ids. What drifts and is never moved
    otherwise makes none: it goes with the water, and nothing goes past it."""
    out, moved = {}, {id(m.node) for it in scene._timeline_items() if not _shows(it) for h in it._handles() for m in h.get_family()}
    asked = any("_updaters" in vars(h) for h in things)  # a function of the author's own may move whatever it likes
    for h in things:
        how = h.__dict__.get("_rides")
        if how is not None and how.water is water and how.wake > 0 and how.hull is not None and _parts(h):
            if asked or not how.drifts or not _stays(h, moved):
                out[id(h)] = how
    return out


def _shows(item) -> bool:
    """Whether an item of the timeline only brings a thing on or takes it off."""
    from palladion.animation import Add, FadeIn, FadeOut
    from palladion.animation.remove import Remove

    return type(item) in (Add, Remove) or type(item) in (FadeIn, FadeOut) and item.shift_vector is None and not item.point_target and type(
        item.scale_factor) in (int, float) and item.scale_factor == 1


def _stays(thing, moved: set) -> bool:
    """Whether no animation and no formula of the script can move `thing` or a part of it, by itself or by what holds it."""
    seen, nodes = set(), [m.node for m in thing.get_family() if m.node is not None]
    while nodes:
        n = nodes.pop()
        if id(n) in seen:
            continue
        seen.add(id(n))
        if id(n) in moved or n.clips() or n.authored_exprs():
            return False
        if n.parent is not None:
            nodes.append(n.parent)
    return True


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


def _begun(how: Ride, seconds, waves: tuple) -> tuple:
    """How much of the waves there is `seconds` after the thing came to float."""
    if how.since is None:
        return waves
    s = X.minimum(seconds / EASE, 1.0)
    s = s * s * (3.0 - 2.0 * s)
    return tuple(v * s for v in waves)


def _turned(lean_x, lean_y) -> tuple:
    """What a lean along x and along y turns a thing by, about y and then about x: the vector and the number of its quaternion, and
    where that takes (0, 0, 1)."""
    a, b = -.5 * X.arctan(lean_x), .5 * X.arctan(lean_y)
    sa, ca, sb, cb = X.sin(a), X.cos(a), X.sin(b), X.cos(b)
    sin_a, cos_a, sin_b, cos_b = 2 * sa * ca, ca * ca - sa * sa, 2 * sb * cb, cb * cb - sb * sb
    return (sb * ca, cb * sa, sb * sa), cb * ca, (sin_a, -cos_a * sin_b, cos_a * cos_b)


def _size_of(M: list):
    """How much larger a thing is in the scene than in the space that `M` takes from: along its three axes together."""
    return X.sqrt(sum(M[j][k] * M[j][k] for j in range(3) for k in range(3)) / 3)


def _carry_rows(copies, how: Ride) -> None:
    """Many things, the rows of a table: where each stands and how it is turned become formulas of its row, which the card works out,
    where it reads the water too."""
    node, table = copies.node, copies.rows.table
    widths = {c.name: c.width for c in table.columns}

    def of(what: str, otherwise: tuple) -> list:
        name = node.by[what]
        return list(otherwise) if name is None else [table.cell(name, k) for k in range(widths[name])]

    place, turn, size = of("place", (0.0, 0.0, 0.0)), of("turn", (0.0, 0.0, 0.0, 1.0)), of("size", (1.0,))
    M = [[node.read_world(4 * k + j) for k in range(4)] for j in range(3)]  # rows of it
    x, y, z = (sum((M[j][k] * place[k] for k in range(3)), M[j][3]) for j in range(3))
    scale = _size_of(M)
    seconds = X.time() if how.since is None else X.maximum(X.time(since=how.since), 0.0)
    water = how.water if hasattr(type(how.water), "_bears") else _Formula(how.water)
    dx, dy, up, *lean = _begun(how, seconds, water._bears_rows(x, y, copies._across() * scale * _wider(size), how.drifts, seconds))
    if not how.drifts:
        dx = dy = 0.0
    v, w, above = _turned(*lean)
    to = [c - M[j][3] for j, c in enumerate((x + dx + z * above[0], y + dy + z * above[1], up + z * above[2]))]
    # Into the copies' own space, which may be turned, stretched and mirrored: by the cofactors, whose sign an axis goes by too.
    inverse = [[M[(k + 1) % 3][(j + 1) % 3] * M[(k + 2) % 3][(j + 2) % 3] - M[(k + 1) % 3][(j + 2) % 3] * M[(k + 2) % 3][(j + 1) % 3]
                for k in range(3)] for j in range(3)]
    whole = sum(M[0][k] * inverse[k][0] for k in range(3))
    whole = X.where(X.eq(whole, 0.0), 1.0, whole)  # shrunk to nothing: it is not seen
    square = X.maximum(scale * scale, 1e-30)
    q = *(sum(inverse[j][k] * v[k] for k in range(3)) / square for j in range(3)), w
    long = X.sqrt(sum(c * c for c in q))  # 1 but where the copies' space is stretched, in which a lean is a turn only nearly
    (qx, qy, qz, w), (px, py, pz, pw) = [c / long for c in q], turn
    placed, turned = (_unused(f"{what} afloat", widths) for what in ("place", "turn"))
    table.formula(placed, [sum(inverse[j][k] * to[k] for k in range(3)) / whole for j in range(3)], "place")
    table.formula(turned, (w * px + qx * pw + qy * pz - qz * py, w * py - qx * pz + qy * pw + qz * px, w * pz + qx * py - qy * px + qz * pw,
                           w * pw - qx * px - qy * py - qz * pz), "turn")
    node.by = {**node.by, "place": placed, "turn": turned}


def _unused(name: str, names) -> str:
    """Two fleets may stand by one table."""
    return next(n for i in range(len(names) + 1) if (n := f"{name} {i}" if i else name) not in names)


def _wider(size: list):
    return size[0] if len(size) == 1 else X.maximum(size[0], size[1])


class _Ask:
    """Where one copy is that would stand at `at` on still water, `across` wide in the scene: worked out on the processor when the
    whole script has said what the water is. `about`: how wide it is as a number, under the scales of `node` and what holds it, which
    the waves of a sea are chosen by."""

    def __init__(self, how: Ride, at: list, across, about: float, node):
        self.how, self.at, self.across, self.about, self.node, self.answer = how, at, across, about, node, None

    def answered(self) -> tuple:
        if self.answer is None:
            how, (x, y, z) = self.how, self.at
            seconds = X.time() if how.since is None else X.maximum(X.time(since=how.since), 0.0)
            if hasattr(type(how.water), "_bears"):
                got = how.water._bears(x, y, Body((.5 * self.about * _scaled(self.node),) * 2), how.drifts, seconds)
            else:
                got = _Formula(how.water)._bears_rows(x, y, self.across, how.drifts, seconds)
            dx, dy, up, *lean = _begun(how, seconds, got)
            if not how.drifts:
                dx = dy = 0.0
            _, _, above = _turned(*lean)
            self.answer = tuple(X.lift(v) for v in (dx + z * above[0], dy + z * above[1], up + z * above[2] - z))
        return self.answer


def _scaled(node) -> float:
    """How much larger a node is in the scene, as far as its own scale and those above it are numbers."""
    out = 1.0
    while node is not None:
        given = [s for s in getattr(node, "scale", ()) if not is_expr(s)]
        out *= abs(math.prod(map(float, given))) ** (1 / len(given)) if given else 1.0
        node = node.parent
    return max(round(out, 3), 1e-3)


def carried(copies, how: Ride, at: list, world: list, size) -> list:
    """Where the copy is that would stand at `at` on still water, for who reads one of them."""
    from palladion.mobject import ValueTracker

    size = [1.0] if size is None else list(size) if isinstance(size, (tuple, list, np.ndarray)) else [size]
    wide = _wider(size)
    ask = _Ask(how, at, copies._across() * _size_of(world) * wide, 2 * max(how.body.half) * (1.0 if is_expr(wide) else float(wide)), copies.node)
    moved = [ValueTracker(0.0) for _ in range(3)]
    for k, t in enumerate(moved):
        _told[t.node] = ask, k
    return [v + t.get_value() for v, t in zip(at, moved)]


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
    along, across, up, lean_x, lean_y = _begun(how, seconds, (along, across, up, lean_x, lean_y))
    # turned about y, then about x, both about the place where the thing meets still water
    a, b = -.5 * X.arctan(lean_x), .5 * X.arctan(lean_y)
    sa, ca, sb, cb = X.sin(a), X.cos(a), X.sin(b), X.cos(b)
    waves.rotation = (sb * ca, cb * sa, sb * sa, cb * ca)
    cos_a, sin_a, cos_b, sin_b = ca * ca - sa * sa, 2 * sa * ca, cb * cb - sb * sb, 2 * sb * cb
    waves.translation = (x + along - x * cos_a, y + across - y * cos_b - x * sin_a * sin_b, up - y * sin_b + x * sin_a * cos_b)
