"""Gradients on nodes (C2): how a gradient an author gives a shape becomes the package's definitions, the shape's
own, how it is read back, and what a clip writes to turn one into another.

A painted path holds, for its fill or its stroke, a gradient node with its list of colours. All that a gradient says in
numbers (its colours, their places and opacities, its two circles) are properties of those nodes, so a change of them is a
change of a property like any other, and what the nodes hold is what the shape is painted with: `given` reads it back. How
many colours there are, their mix, the spread, whether it is linear or radial and what box it lies in are fixed for the
whole scene. So `expect` notes each gradient an animation will turn a shape into, and `put` lays one that all of them fit
into; a shape that is painted with a colour until then has that colour at every stop.

The shape's own `fill_color` stays a colour, the gradient's in its middle, for what draws the shape with one colour."""

from __future__ import annotations

import weakref
from dataclasses import replace

import numpy as np

from palladion.core import GradientStop, PaintUse, StopList
from palladion.core import LinearGradient as LinearNode
from palladion.core import RadialGradient as RadialNode
from palladion.core.nodes import MIXES, SPREADS, LatticeLines, _Path2D
from palladion.expr import Expr
from palladion.theme.colors import _computed

from .gradients import Gradient, Stop, as_gradient, gradient_of

PARTS = ("fill", "stroke")
_NAMES = {number: name for number, name in ((MIXES[n], n) for n in MIXES)}
_SPREAD_NAMES = {number: name for number, name in ((SPREADS[n], n) for n in SPREADS)}
# node -> {part: the gradients animations made so far turn it into, each with its animation's place in the order the
# script made things (`making_order`)}; not a copy's.
_LATER: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()


def part_of(name: str) -> str:
    """The part a paint property's name is of: "fill_color" gives "fill"."""
    return name.partition("_")[0]


def paint_of(node, part: str) -> PaintUse | None:
    return getattr(node, f"{part}_paint", None)


def takes_gradients(node) -> bool:
    return isinstance(node, _Path2D) and not isinstance(node, LatticeLines)


# -- where a gradient lies ---------------------------------------------------------------------------------------
def _through(outer, inner) -> tuple:
    """The affine map `inner`, then `outer`, as six numbers each."""
    a, b, c, d, e, f = outer
    p, q, r, s, t, u = inner
    return (a * p + c * q, b * p + d * q, a * r + c * s, b * r + d * s, a * t + c * u + e, b * t + d * u + f)


def _inverse(m) -> tuple:
    a, b, c, d, e, f = m
    det = a * d - b * c
    if det == 0:
        raise ValueError("a shape without width or height has no place for a gradient of the scene")
    return (d / det, -b / det, -c / det, a / det, (c * f - d * e) / det, (b * e - a * f) / det)


def _scene_from_local(node) -> tuple:
    """The map from the coordinates `node` is drawn in to the scene's (or to those of the card it lies on), as six
    numbers, where its owners stand before the timeline."""
    from palladion.ir import schema_fb as fb
    from palladion.mobject.frame import linear_of
    from palladion.mobject.membership import _is_root

    def number(v) -> float:
        if isinstance(v, Expr):
            raise NotImplementedError(f"a gradient placed in the scene (start and end, at, across) on {_named(node)}, "
                                      "whose place follows a value: give it one that lies in its own box (direction, center)")
        return float(v)

    m, n = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0), node
    while n is not None and not _is_root(n):
        if n.parent is not None and n.parent.KIND in (fb.NodeKind.FlexContainer, fb.NodeKind.GridContainer):
            raise NotImplementedError(f"a gradient placed in the scene (start and end, at, across) on {_named(node)}, "
                                      "which a layout places: give it one that lies in its own box (direction, center)")
        L, t = linear_of(n), n.base("translation")
        if number(L[2, 0]) or number(L[2, 1]):
            break
        m = _through(tuple(map(number, (L[0, 0], L[1, 0], L[0, 1], L[1, 1], t[0], t[1]))), m)
        n = n.parent
    return m


def _named(node) -> str:
    return repr(node.key) if node.key else f"a {node.type_name}"


def _box_of(other) -> tuple:
    """The box of an object, as a map from a gradient's -1 to 1."""
    from palladion.theme.constants import DL, UR

    low, high = other.get_critical_point(DL), other.get_critical_point(UR)
    if any(isinstance(v, Expr) for v in (*low[:2], *high[:2])):
        raise NotImplementedError(f"a gradient across {other!r}, whose box follows a value: give it start and end (at and "
                                  "radius for a radial one)")
    w, h = (float(high[k] - low[k]) / 2 for k in (0, 1))
    if w <= 0 and h <= 0:
        raise ValueError(f"a gradient across {other!r}, which has no size")
    return (w or 1.0, 0.0, 0.0, h or 1.0, float(low[0]) + w, float(low[1]) + h)


class InScene:
    """A place in the scene, or across an object, as they stand before the timeline: worked out when the package is
    written, so it is the same however the shape came to stand where it does. `moved` is where plays had taken it, as a
    map of the scene, when it was copied from a shape on screen. The script's shadow of a shape (`copying.SHADOW`) has
    the shape's own node as `base`, whose place before the timeline counts."""

    def __init__(self, across, moved=None, base=None):
        self.across, self.moved, self.base = across, moved, base

    def __call__(self, node) -> tuple:
        place = _inverse(_scene_from_local(self.base or node))
        if self.moved is not None:
            place = _through(place, self.moved)
        return place if self.across is None else _through(place, _box_of(self.across))

    def copied(self, node, memo: dict, shadow: bool) -> InScene:
        """The place on a copy of `node`: across the copy of what it lay across, where that is copied too."""
        if shadow:
            return InScene(self.across, self.moved, self.base or node)
        if self.base is None:
            return InScene(self.across and memo.get(id(self.across), self.across), self.moved)
        try:
            moved = _through(_scene_from_local(node), _inverse(_scene_from_local(self.base)))
        except (NotImplementedError, ValueError):  # it follows a value, or has no size: as it stands
            return InScene(self.across, self.moved)
        return InScene(self.across, moved if self.moved is None else _through(moved, self.moved))


def copied(node, copy, memo: dict, shadow: bool) -> None:
    """After `copy` was made of `node`: its gradients lie where they should."""
    for part in PARTS:
        use = paint_of(copy, part)
        if use is not None and isinstance(use.place, InScene):
            setattr(copy, f"{part}_paint", replace(use, place=use.place.copied(node, memo, shadow)))


def _use(node, gradient: Gradient) -> PaintUse:
    own = gradient.across is None and not gradient.in_scene
    return PaintUse(node, None, "box") if own else PaintUse(node, InScene(gradient.across), "user")


def _ends(gradient: Gradient) -> tuple:
    """Its two circles where its node has them: a shape's own box runs from 0 to 1 there."""
    if gradient.across is not None or gradient.in_scene:
        return gradient.ends
    return tuple((.5 + .5 * x, .5 + .5 * y, .5 * r) for x, y, r in gradient.ends)


# -- laying one, and reading it back -------------------------------------------------------------------------------
def _values(paint, stops, ends) -> list:
    """What the nodes of a gradient hold, as (node, property, components)."""
    out = [(paint, "start", tuple(ends[0])), (paint, "end", tuple(ends[1]))]
    for n, s in zip(paint.stop_list().children, stops, strict=True):
        out += [(n, "offset", (s.at,)), (n, "fill_color", tuple(s.color)), (n, "opacity", (s.opacity,))]
    return out


def remove(node, part: str) -> None:
    use = paint_of(node, part)
    if use is not None:
        node.children[:] = [c for c in node.children if c is not use.node]
        use.node.parent = None
        setattr(node, f"{part}_paint", None)


def lay(node, part: str, gradient: Gradient, count: int = 0, of: PaintUse | None = None) -> None:
    """Paints the `part` of `node` with `gradient`, written as `count` colours at least: its own from then on, whatever
    painted it before. It lies where `of`, a use of one like it, says, where that is given."""
    stops = gradient.with_count(max(count, len(gradient.stops)))
    remove(node, part)
    made = [GradientStop() for _ in stops]
    paint = (RadialNode if gradient.radial else LinearNode)(
        StopList(*made), spread=gradient.spread, mix=gradient.mix, premultiplied=True, type_name=f"{part.title()}Gradient")
    paint.along_sheen = gradient.along_sheen
    node.add(paint)
    use = _use(paint, gradient) if of is None else replace(of, node=paint)
    setattr(node, f"{part}_paint", use)
    for n, prop, value in _values(paint, stops, _ends(gradient)):
        setattr(n, prop, value if len(value) > 1 else value[0])


def _base(n, prop: str) -> tuple:
    v = n.base(prop)
    return v if isinstance(v, tuple) else (v,)


def read(node, part: str, value=_base) -> Gradient | None:
    """The gradient `node`'s `part` is painted with, each number as `value(node, property)` gives it (their base unless
    said); None where it has none."""
    use = paint_of(node, part)
    if use is None or not isinstance(use.node, (LinearNode, RadialNode)):
        return None
    paint, own = use.node, use.unit == "box"
    ends = [value(paint, prop) for prop in ("start", "end")]
    if own:
        ends = [(2 * x - 1, 2 * y - 1, 2 * r) for x, y, r in ends]
    stops = tuple(Stop(value(n, "offset")[0], _computed(value(n, "fill_color")), value(n, "opacity")[0])
                  for n in paint.stop_list().children)
    across = use.place.across if isinstance(use.place, InScene) else None
    out = gradient_of(isinstance(paint, RadialNode), stops, tuple(ends), _NAMES[paint.mix], _SPREAD_NAMES[paint.spread],
                      across, in_scene=not own and across is None)
    out.along_sheen = vars(paint).get("along_sheen", False)
    return out


def given(node, part: str) -> Gradient | None:
    """What a getter answers for a colour of `node`: its gradient, None where one colour paints it."""
    got = read(node, part)
    if got is None or any(isinstance(v, Expr) for v in got._numbers()):
        return got
    if all(s.opacity == 1.0 and tuple(s.color) == tuple(got.stops[0].color) for s in got.stops):
        return None
    return got


def whole(node) -> list:
    """The nodes of the gradient that `node`, one of them, is part of, none where it is of none: what follows a value in
    one of them makes one paint with the rest."""
    while isinstance(node, (GradientStop, StopList)):
        node = node.parent
    return [node, *node.stop_list().children] if isinstance(node, (LinearNode, RadialNode)) else []


def _frame(gradient: Gradient) -> tuple:
    return gradient.in_scene, None if gradient.across is None else id(gradient.across)


def check_pair(node, a: Gradient, b: Gradient) -> None:
    """Refuses to turn `a` into `b` on `node` where no one gradient is both."""
    who = _named(node)
    if a.radial != b.radial:
        raise NotImplementedError(f"{a!r} does not turn into {b!r} on {who}, one being linear and the other radial: lay a "
                                  "second shape with the other gradient over it and fade that in")
    for what, x, y in (("mix", a.mix, b.mix), ("spread", a.spread, b.spread)):
        if x != y:
            raise NotImplementedError(f"the gradients that paint {who} in turn have {what}={x!r} and {what}={y!r}: it is "
                                      "fixed for the scene, so give both the same")
    if _frame(a) != _frame(b):
        raise NotImplementedError(f"the gradients that paint {who} in turn lie in different places, as one in the shape's "
                                  "own box and one in the scene, or across different objects: give both the same way of "
                                  "placing it")


def put(node, part: str, paint) -> None:
    """The base of `node`'s `part`: a gradient or a colour, laid so that it can turn into all that `expect` noted."""
    own = [paint] if isinstance(paint, Gradient) else []
    every = own + [g for _, g in _LATER.get(node, {}).get(part, [])]
    if not every:
        return remove(node, part)
    for g in every[1:]:
        check_pair(node, every[0], g)
    lay(node, part, as_gradient(paint, every[0]), max(len(g.stops) for g in every))


def listed(node, part: str) -> Gradient | None:
    """The gradient that Manim's list of colours made of the `part`, which the sheen's direction turns."""
    got = given(node, part)
    return got if got is not None and got.along_sheen else None


def expect(node, part: str, gradient: Gradient, line: int) -> None:
    """An animation made at `line` (its `_made_seq`) will paint the `part` of `node` with `gradient`."""
    now, use = given(node, part), paint_of(node, part)
    later = _LATER.setdefault(node, {}).setdefault(part, [])
    if any(gradient is g for _, g in later):
        return
    later.append((line, gradient))
    try:
        if now is None:
            put(node, part, _computed(node.base(f"{part}_color")))
        else:  # as it lies, which a copy of a shape on screen has from there
            for _, g in later:
                check_pair(node, now, g)
            lay(node, part, now, max(len(g.stops) for g in (now, *(g for _, g in later))), use)
    except NotImplementedError:
        later.pop()
        raise


def targets(node, part: str, paint) -> list:
    """What a clip that paints the `part` of `node` with `paint`, a gradient or a colour, moves beside its colour, as
    (node, property, components): each to its value at the end."""
    use = paint_of(node, part)
    if use is None:
        return []
    stops = use.node.stop_list().children
    if not isinstance(paint, Gradient):  # its colours become one; places and ends stay
        return [x for n in stops for x in ((n, "fill_color", tuple(paint)), (n, "opacity", (1.0,)))]
    return _values(use.node, paint.with_count(len(stops)), _ends(paint))


# -- a shape that turns into another ---------------------------------------------------------------------------------
def _by(node, part: str, line: int) -> Gradient | None:
    """The gradient of `node` that what is made at `line` finds, or one an animation made before it turns it into: None
    where one colour paints it until then."""
    got = given(node, part)
    if got is None and any(at < line for at, _ in _LATER.get(node, {}).get(part, [])):
        return read(node, part)
    return got


def room(node, part: str, ends, who: str, line: int) -> None:
    """Before a change of shape made at `line`, which `node` draws: a gradient on it that can also be what paints the
    leaves `ends`, which it goes from and to, where one of them has any."""
    found = [g for n in ends if n is not None and n is not node and (g := _by(n, part, line)) is not None]
    if any(_frame(g) != (False, None) for g in found):
        raise NotImplementedError(f"{who}: one of its shapes has a gradient placed in the scene (start and end, at, "
                                  "across), and a shape that turns into another carries only one that lies in its own box "
                                  "(direction, center)")
    own, use = read(node, part), paint_of(node, part)
    if not found:
        return
    for g in found:
        check_pair(node, own or found[0], g)
    count = max(len(g.stops) for g in found)
    if own is None:
        lay(node, part, as_gradient(_computed(_base(node, f"{part}_color")), found[0]), count)
    elif len(own.stops) < count:
        lay(node, part, own, count, use)


def now(n, prop: str) -> tuple:
    """What a node holds: the number it was given, or a read of what the timeline makes of it."""
    base = _base(n, prop)
    if not n.clips(prop) and not any(isinstance(v, Expr) for v in base):
        return base
    return tuple(n.read(prop, k) for k in range(len(base)))


def _turned(n, node, gradient: Gradient) -> Gradient:
    """A gradient of `n`'s own box, in the box of what `node` draws: it turns with `n`, to the quarter turn exactly, and
    near it between."""
    def turns(n) -> bool:
        while n is not None:
            if any(n.clips(p) for p in ("angle", "rotation")) or not n.is_unturned():
                return True
            n = n.parent
        return False

    def way(n) -> tuple:
        if not turns(n):
            return 1.0, 0.0
        a, b = (n.read_world(k, captured=True) for k in (0, 1))
        size = (a * a + b * b) ** .5
        return a / size, b / size

    if not turns(n) and not turns(node):
        return gradient
    (a, b), (p, q) = way(n), way(node)
    c, s = a * p + b * q, b * p - a * q
    return gradient_of(gradient.radial, gradient.stops, tuple((c * x - s * y, s * x + c * y, r) for x, y, r in gradient.ends),
                       gradient.mix, gradient.spread, None, in_scene=False)


def ends(node, part: str, source, target, value) -> list:
    """For each number of the gradient of `node`, which draws a change of shape, `(its node, property, components at the
    source, at the target)`, as the change begins; `source` and `target` are leaves, colours, or None: the node's own.
    `value(node, property)` gives what a node holds then."""
    use = paint_of(node, part)
    if use is None:
        return []
    like, sides = read(node, part), []
    for n in (source, target):
        if n is None:
            sides.append(None)
            continue
        g = None if isinstance(n, tuple) else read(n, part, value)
        if g is None or _frame(g) != (False, None) or g.radial != like.radial:  # one colour until an animation after this
            g = as_gradient(_computed(n if isinstance(n, tuple) else value(n, f"{part}_color")), like)
        else:
            g = _turned(n, node, g)
        sides.append([v for _, _, v in _values(use.node, g.with_count(len(like.stops)), _ends(g))])
    return [(n, prop, *(None if side is None else side[k] for side in sides))
            for k, (n, prop, _) in enumerate(_values(use.node, like.stops, _ends(like)))]


def carry(source, to, value=now) -> None:
    """Paints `to` with the gradients of `source`, as they are and as they change: beside its colours, which hold only
    what lies in the middle of one."""
    for part in PARTS:
        gradient = read(source, part, value)
        if gradient is None or not takes_gradients(to):
            remove(to, part)
        else:
            lay(to, part, gradient)


def between(to, first, last, share) -> None:
    """Paints `to` with what lies `share` of the way from the gradients of `first` to those of `last`."""
    for part in PARTS:
        ends = [read(n, part, now) for n in (first, last)]
        some = [g for g in ends if g is not None]
        if not some:
            continue
        if len(some) == 2:
            check_pair(to, *some)
        a, b = (as_gradient(_computed(now(n, f"{part}_color")), some[0]) if g is None else g
                for n, g in zip((first, last), ends, strict=True))
        count = max(len(a.stops), len(b.stops))
        lay(to, part, some[0], count)
        node = paint_of(to, part).node
        for (n, prop, x), (_, _, y) in zip(_values(node, a.with_count(count), _ends(a)),
                                           _values(node, b.with_count(count), _ends(b)), strict=True):
            v = tuple(p + share * (q - p) for p, q in zip(x, y, strict=True))
            setattr(n, prop, v if len(v) > 1 else v[0])


def nodes_of(node, parts=PARTS) -> list:
    """The nodes of `node`'s gradients that a clip may write."""
    out = []
    for part in parts:
        use = paint_of(node, part)
        if use is not None and isinstance(use.node, (LinearNode, RadialNode)):
            out += [use.node, *use.node.stop_list().children]
    return out


def part_with(node, inner) -> str:
    """The part of `node` that `inner`, a node of one of its gradients, paints."""
    return next(p for p in PARTS if any(n is inner for n in nodes_of(node, (p,))))


def alike(node, other) -> None:
    """Gives `node`, a copy of `other` made before an animation found it another gradient, as many colours."""
    for part in PARTS:
        like, now = read(other, part), read(node, part)
        if like is not None and (now is None or len(now.stops) != len(like.stops)):
            use = None if now is None else paint_of(node, part)
            lay(node, part, as_gradient(_computed(node.base(f"{part}_color")), like) if now is None else now,
                len(like.stops), use)


def middle(gradient: Gradient):
    """The colour in the middle of `gradient`: the first that is numbers, where its places or colours follow a value."""
    stops = gradient.stops
    if not any(isinstance(x, Expr) for x in gradient._numbers()):
        for a, b in zip(stops, stops[1:]):
            if a.at <= .5 <= b.at and a.at < b.at:
                return gradient._between(a, b, (.5 - a.at) / (b.at - a.at)).color
    fixed = [s.color for s in stops if not any(isinstance(c, Expr) for c in s.color)]
    return fixed[0] if fixed else _computed(np.zeros(3))
