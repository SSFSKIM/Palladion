"""Gradients on nodes (C2): how a gradient an author gives a shape becomes the package's definitions, the shape's
own, and what a clip writes to turn one into another.

A painted path holds, for its fill or its stroke, a gradient node with its list of colours. All that a gradient says in
numbers (its colours, their places and opacities, its two circles) are properties of those nodes, so a change of them is a
change of a property like any other. How many colours there are, their mix, the spread, whether it is linear or radial and
what box it lies in are fixed for the whole scene; `settle` gives a shape one shape of gradient that all it will ever be
painted with fit into."""

from __future__ import annotations

import numpy as np

from palladion.core import GradientStop, PaintUse, StopList
from palladion.core import LinearGradient as LinearNode
from palladion.core import RadialGradient as RadialNode
from palladion.core.nodes import MIXES, SPREADS
from palladion.expr import Expr

from .gradients import Gradient, as_gradient

PARTS = ("fill", "stroke")
_BOX = (0.5, 0.0, 0.0, 0.5, 0.5, 0.5)  # from a gradient's -1 to 1 to the box's 0 to 1


def paint_of(node, part: str) -> PaintUse | None:
    return getattr(node, f"{part}_paint", None)


def _mapped(m, end) -> tuple:
    """A circle of `ends` through a map without a turn whose two axes scale alike."""
    a, _, _, d, e, f = m
    x, y, r = end
    return (a * x + e, d * y + f, a * r)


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


def scene_from_local(handle) -> tuple:
    """The map from the coordinates `handle`'s node is drawn in to the scene's, as six numbers."""
    from palladion.mobject.frame import linear_of
    from palladion.mobject.membership import scene_affine

    def number(v):
        if isinstance(v, Expr):
            raise NotImplementedError(f"a gradient placed in the scene (start and end, at, across) on {handle!r}, whose "
                                      "place follows a value: give it one that lies in its own box (direction, center)")
        return float(v)

    node = handle.node
    L, t = linear_of(node), [number(v) for v in node.base("translation")]
    m = (L[0, 0], L[1, 0], L[0, 1], L[1, 1], t[0], t[1])
    above = scene_affine(handle)
    if above is not None:
        A, b = above
        m = _through((A[0, 0], A[1, 0], A[0, 1], A[1, 1], number(b[0]), number(b[1])), m)
    return tuple(float(v) for v in m)


def _box_of(other) -> tuple:
    """The box of an object, as a map from a gradient's -1 to 1."""
    from palladion.theme.constants import DL, UR

    low, high = other.get_critical_point(DL), other.get_critical_point(UR)
    if any(isinstance(v, Expr) for v in (*low[:2], *high[:2])):
        raise NotImplementedError(f"a gradient across {other!r}, whose box follows a value: give it start and end (at and "
                                  "radius for a radial one) as those values")
    w, h = (float(high[k] - low[k]) / 2 for k in (0, 1))
    if w <= 0 and h <= 0:
        raise ValueError(f"a gradient across {other!r}, which has no size")
    return (w, 0.0, 0.0, h, float(low[0]) + w, float(low[1]) + h)


def frame_for(handle, gradient: Gradient) -> tuple:
    """`(unit, place, ends)`: where `gradient` lies on `handle`'s node, and its two circles there."""
    if gradient.across is None and not gradient.in_scene:
        return "box", None, tuple(_mapped(_BOX, end) for end in gradient.ends)
    place = _inverse(scene_from_local(handle))
    if gradient.across is not None:
        place = _through(place, _box_of(gradient.across))
    elif place == (1.0, 0.0, 0.0, 1.0, 0.0, 0.0):
        place = None
    return "user", place, gradient.ends


def _kind(gradient: Gradient) -> tuple:
    return gradient.radial, MIXES[gradient.mix], SPREADS[gradient.spread]


def _has(node) -> tuple:
    return isinstance(node, RadialNode), node.mix, node.spread


def remove(node, part: str) -> None:
    use = paint_of(node, part)
    if use is not None:
        node.children[:] = [c for c in node.children if c is not use.node]
        use.node.parent = None
        setattr(node, f"{part}_paint", None)


def lay(handle, part: str, gradient: Gradient, count: int | None = None) -> None:
    """Paints the `part` of `handle`'s node with `gradient`, written as `count` colours (its own number unless said):
    the node's own from then on, whatever painted it before."""
    node = handle.node
    unit, place, ends = frame_for(handle, gradient)
    stops = gradient.with_count(max(count or 0, len(gradient.stops)))
    remove(node, part)
    made = [GradientStop() for _ in stops]
    paint = (RadialNode if gradient.radial else LinearNode)(
        StopList(*made), spread=gradient.spread, mix=gradient.mix, premultiplied=True, type_name=f"{part.title()}Gradient")
    node.add(paint)
    setattr(node, f"{part}_paint", PaintUse(paint, place, unit))
    for n, prop, value in _values(paint, stops, ends):
        setattr(n, prop, value)


def _values(paint, stops, ends) -> list:
    """What the nodes of a gradient hold, as (node, property, value)."""
    out = [(paint, "start", ends[0]), (paint, "end", ends[1])]
    for n, s in zip(paint.stop_list().children, stops, strict=True):
        out += [(n, "offset", s.at), (n, "fill_color", tuple(s.color)), (n, "opacity", s.opacity)]
    return out


def plain(node, part: str) -> Gradient | None:
    """What a node says of its gradient whose colours are all one, for `settle`: a shape painted with a colour."""
    return None if paint_of(node, part) is None else node.__dict__.get(f"_{part}_gradient")


def settle(handle, part: str, now, later) -> None:
    """Readies the `part` of `handle`'s node, painted with `now` (a gradient or a colour), to turn into `later` (the same)
    and back: a gradient of one kind, in one frame, with as many colours as either needs. Refused by name where the two
    have no such shape."""
    first, then = (g if isinstance(g, Gradient) else None for g in (now, later))
    like = first or then
    if like is None:
        return
    first, then = as_gradient(now, then) if first is None else first, as_gradient(later, first) if then is None else then
    check_pair(handle, first, then)
    use, count = paint_of(handle.node, part), max(len(first.stops), len(then.stops))
    if use is None or len(use.node.stop_list().children) < count:
        lay(handle, part, first, count)


def check_pair(handle, a: Gradient, b: Gradient) -> None:
    """Refuses to turn `a` into `b` on `handle` where no one gradient is both."""
    if a.radial != b.radial:
        raise NotImplementedError(f"{a!r} does not turn into {b!r} on {handle!r}, one being linear and the other radial: "
                                  "lay a second shape with the other gradient over it and fade that in")
    for what, x, y in (("mix", a.mix, b.mix), ("spread", a.spread, b.spread)):
        if x != y:
            raise NotImplementedError(f"the gradients that paint {handle!r} in turn have {what}={x!r} and {what}={y!r}: it is "
                                      "fixed for the scene, so give both the same")
    if frame_for(handle, a)[:2] != frame_for(handle, b)[:2]:
        raise NotImplementedError(f"the gradients that paint {handle!r} in turn lie in different places, one in the shape's box "
                                  "and one in the scene, or across different objects: give both the same way of placing it")


def targets(handle, part: str, paint) -> list:
    """What a clip that paints the `part` of `handle` with `paint`, a gradient or a colour, moves, as (node, property,
    components): each to its value at the end."""
    use = paint_of(handle.node, part)
    gradient = paint if isinstance(paint, Gradient) else None
    stops = use.node.stop_list().children
    if gradient is None:  # its colours become one; places and ends stay
        c = tuple(as_gradient(paint, _ONE).stops[0].color)
        return [x for n in stops for x in ((n, "fill_color", c), (n, "opacity", (1.0,)))]
    ends = frame_for(handle, gradient)[2]
    return [(n, prop, value if isinstance(value, tuple) else (value,))
            for n, prop, value in _values(use.node, gradient.with_count(len(stops)), ends)]


class _One:
    stops = (None,)


def moved(place, m) -> tuple:
    """`place` after its shape's own coordinates went through the map `m`."""
    return _through(m, place if place is not None else (1.0, 0.0, 0.0, 1.0, 0.0, 0.0))


def as_map(L, t=(0.0, 0.0)) -> tuple:
    L = np.asarray(L, dtype=float)
    return (float(L[0, 0]), float(L[1, 0]), float(L[0, 1]), float(L[1, 1]), float(t[0]), float(t[1]))
