"""Gradients and pictures on nodes (C2): how a gradient an author gives a shape becomes the package's definitions, the shape's
own, how it is read back, and what a clip writes to turn one into another.

A painted path holds, for its fill or its stroke, a gradient node with its list of colours. All that a gradient says in
numbers (its colours, their places and opacities, its two circles) are properties of those nodes, so a change of them is a
change of a property like any other, and what the nodes hold is what the shape is painted with: `given` reads it back. How
many colours there are, their mix, the spread, whether it is linear or radial and what box it lies in are fixed for the
whole scene. So `expect` notes each gradient an animation will turn a shape into, and `put` lays one that all of them fit
into; a shape that is painted with a colour until then has that colour at every stop.

The shape's own `fill_color` stays a colour, the gradient's in its middle, for what draws the shape with one colour.

A picture an author gives (`ImagePaint`) is a node of the shape's too, which holds in numbers how large it is, where and how
far turned (`images.py`); the picture itself, and whether it is there again past its edges, are fixed. An image that a
file brought, or an `ImageMobject`'s, has no such author: it is there under any colour (`mobject/svg.py` PaintedShape).

A shader's paint (`shader/effects.py` ShaderPaint) is a node of the scene that shapes share, as surfaces do a material, and is no
child of any: its fields change, and which shader a shape is painted by is fixed."""

from __future__ import annotations

import contextlib
import weakref
from dataclasses import replace
from typing import Callable

import numpy as np

from palladion import expr as X
from palladion.core import GradientStop, PaintUse, Path, StopList
from palladion.core import ImagePaint as ImageNode
from palladion.core import LinearGradient as LinearNode
from palladion.core import RadialGradient as RadialNode
from palladion.core import Shader, SoftPicture, Tracker
from palladion.core.nodes import MIXES, SPREADS, LatticeLines, _Path2D
from palladion.core.properties import LINEAR
from palladion.expr import Expr
from palladion.ir.schema_fb import PathVerb
from palladion.mobject.values import fold
from palladion.theme.colors import Color, _computed

from .gradients import Gradient, Paint, Stop, as_gradient, gradient_of
from .images import ImagePaint, corner, slid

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
    if not isinstance(det, Expr) and det == 0:
        raise ValueError("a shape without width or height has no place for a gradient of the scene")
    return (d / det, -b / det, -c / det, a / det, (c * f - d * e) / det, (b * e - a * f) / det)


def affine(old: np.ndarray, new: np.ndarray) -> tuple:
    """The affine map that takes the points `old` to `new`, as a paint's place has it. Points on one line, or at one place,
    do not say what becomes of the rest: it is turned and scaled as they are."""
    a, b = old.mean(0), new.mean(0)
    u, s, vt = np.linalg.svd(old - a, full_matrices=False)
    rank = int(np.sum(s > 1e-9 * max(s[0], 1e-300))) if len(s) else 0
    if rank == 2:
        m = vt.T @ np.diag(1 / s) @ u.T @ (new - b)
    elif rank == 1:
        along, to = vt[0], (u[:, 0] @ (new - b)) / s[0]
        m = np.outer(along, to) + np.outer((-along[1], along[0]), (-to[1], to[0]))
    else:
        m = np.identity(2)
    return (*m.reshape(-1).tolist(), *(b - a @ m).tolist())


_PLACED = ("gradient placed in the scene (start and end, at, across)",
           "give it one that lies in its own box (direction, center)")


def _scene_from_local(node, what: str = _PLACED[0], instead: str = _PLACED[1], placed: bool = True, number: Callable | None = None,
                      sheet: bool = False) -> tuple:
    """The map from the coordinates `node` is drawn in to the scene's (or to those of the card it lies on), as six
    numbers, where its owners stand before the timeline: what follows a value, as that begins. Not `placed`: only how they turn
    and scale it, and what follows a value does neither. `number`: how that is read, if not as it begins. `sheet`: to those
    of its card in the world also where that lies in the plane of the scene."""
    from palladion.ir import schema_fb as fb
    from palladion.mobject.embed import _card_above
    from palladion.mobject.frame import linear_of
    from palladion.rig.reads import as_it_begins, is_scene

    read = number or as_it_begins

    def number(v) -> float:
        if not isinstance(v, Expr):
            return float(v)
        try:
            return read(v)
        except (NotImplementedError, ValueError) as e:
            raise NotImplementedError(f"a {what} on {_named(node)}, whose place follows what is not known before the film ({e}): "
                                      f"{instead}") from None

    m, n, card = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0), node, _card_above(node) if sheet else None
    while n is not None and n is not card and not is_scene(n):
        if placed and n.parent is not None and n.parent.KIND in (fb.NodeKind.FlexContainer, fb.NodeKind.GridContainer):
            raise NotImplementedError(f"a {what} on {_named(node)}, which a layout places: {instead}")
        if not placed and any(isinstance(v, Expr) for p in LINEAR for v in _base(n, p)):
            n = n.parent
            continue
        L, t = linear_of(n), n.base("translation") if placed else (0.0, 0.0)
        if (number(L[2, 0]) or number(L[2, 1])) and "_laid_flat" not in vars(n):
            break
        m = _through(tuple(map(number, (L[0, 0], L[1, 0], L[0, 1], L[1, 1], t[0], t[1]))), m)
        n = n.parent
    return m


def _named(node) -> str:
    return repr(node.key) if node.key else f"a {node.type_name}"


def _box_of(other) -> tuple:
    """The box of an object, as a map from a gradient's -1 to 1."""
    from palladion.theme.constants import DL, UR

    from palladion.rig.reads import as_it_begins

    ends = [other.get_critical_point(d)[:2] for d in (DL, UR)]
    try:
        low, high = ([as_it_begins(v) if isinstance(v, Expr) else v for v in end] for end in ends)
    except (NotImplementedError, ValueError) as e:
        raise NotImplementedError(f"a gradient across {other!r}, whose box follows what is not known before the film ({e}): give it "
                                  "start and end (at and radius for a radial one)") from None
    w, h = (float(high[k] - low[k]) / 2 for k in (0, 1))
    if w <= 0 and h <= 0:
        raise ValueError(f"a gradient across {other!r}, which has no size")
    return (w or 1.0, 0.0, 0.0, h or 1.0, float(low[0]) + w, float(low[1]) + h)


class InScene:
    """A place in the scene, or across an object.

    **What is said of a point of the scene is said as the shape stands then**, and from there the paint goes with the shape: `way` is the map
    from the scene as it was to the shape's own coordinates, which every edit of its points takes along (`carried`), and what holds
    the shape moves it with the shape. So a picture that was laid on a figure's coat is on the coat wherever the figure is put.

    Across an object it lies as both stand before the timeline: worked out when the package is written. So does the paint of a shape that
    a layout places, or whose place is not known. `moved` is where plays had taken it then, as a map of the scene, when it was copied
    from a shape on screen; the script's shadow of a shape (`copying.SHADOW`) has the shape's own node as `base`, whose place
    before the timeline counts."""

    def __init__(self, across, moved=None, base=None, way=None):
        self.across, self.moved, self.base, self.way = across, moved, base, way

    _says = _PLACED

    def __call__(self, node) -> tuple:
        if self.way is not None:
            return _through(self.way, self.frame(node, self.way))
        place = _inverse(_scene_from_local(self.base or node, *self._says))
        if self.moved is not None:
            place = _through(place, self.moved)
        return _through(place, self.frame(node, place))

    def frame(self, node, place) -> tuple:
        """The map from what the paint counts in to the scene; `place` is the one from the scene to `node`'s own."""
        return (1.0, 0.0, 0.0, 1.0, 0.0, 0.0) if self.across is None else _box_of(self.across)

    def _like(self, across, moved=None, base=None, way=None) -> InScene:
        return InScene(across, moved, base, way)

    def copied(self, node, memo: dict, shadow: bool) -> InScene:
        """The place on a copy of `node`: across the copy of what it lay across, where that is copied too."""
        if self.way is not None:
            return self._like(self.across, way=self.way)
        if shadow:
            return self._like(self.across, self.moved, self.base or node)
        if self.base is None:
            return self._like(self.across and memo.get(id(self.across), self.across), self.moved)
        try:
            moved = _through(_scene_from_local(node), _inverse(_scene_from_local(self.base)))
        except (NotImplementedError, ValueError):  # it follows a value, or has no size: as it stands
            return self._like(self.across, self.moved)
        return self._like(self.across, moved if self.moved is None else _through(moved, self.moved))


def _seen(node, at) -> tuple:
    """Where the object `at` now is, seen from `node` as that now lies: x and y in the node's own coordinates, as the package is
    written. On a card in the world each counts by its place on the card that it lies on, however that stands."""
    from palladion.mobject.embed import on_its_card

    x, y, a, b, c, d, u, v = X.replace_leaves([*tuple(at.live.get_center())[:2], *(node.read_world(k) for k in (0, 1, 4, 5, 12, 13))], on_its_card)
    x, y = fold(x), fold(y)
    x, y, area = x - u, y - v, a * d - b * c
    return (d * x - c * y) / area, (a * y - b * x) / area


def outline_box(node, place, what: str | None = None) -> tuple:
    """The box in the scene of what `node` draws, as a map from -1 to 1; `place` takes the scene to its own."""
    points = node.points if isinstance(node, Path) else node.terms[0][0].reshape(-1) if node.__dict__.get("bent") else ()  # what bends, as drawn
    if not len(points):
        raise NotImplementedError(what.format(_named(node)) if what else
                                  f"a picture that covers {_named(node)}, whose outline is not fixed points: say where it lies "
                                  "and how large it is, `P.ImagePaint(..., width=3, at=P.ORIGIN)`")
    a, b, c, d, e, f = _inverse(place)
    x, y = points[::2], points[1::2]
    points = np.stack([a * x + c * y + e, b * x + d * y + f], 1)
    low, high, k, last = np.full(2, np.inf), np.full(2, -np.inf), 0, points[0]
    for verb in node.verbs:
        count = {PathVerb.Close: 0, PathVerb.QuadTo: 2, PathVerb.CubicTo: 3}.get(int(verb), 1)
        if not count:
            continue
        own = points[k:k + count]
        ends = [own[-1:]]
        if count > 1:  # and where the curve turns back
            p = np.vstack([last, own])
            if count == 2:
                p = np.stack([p[0], (p[0] + 2 * p[1]) / 3, (2 * p[1] + p[2]) / 3, p[2]])
            for axis in (0, 1):
                q = p[:, axis]
                for t in np.roots([-q[0] + 3 * q[1] - 3 * q[2] + q[3], 2 * (q[0] - 2 * q[1] + q[2]), q[1] - q[0]]):
                    if abs(t.imag) < 1e-12 and 0 < t.real < 1:
                        t, u = t.real, 1 - t.real
                        ends.append((np.array([u ** 3, 3 * u * u * t, 3 * u * t * t, t ** 3]) @ p)[None])
        ends = np.vstack(ends)
        low, high = np.minimum(low, ends.min(0)), np.maximum(high, ends.max(0))
        k, last = k + count, own[-1]
    (w, h), (x, y) = (high - low) / 2, (high + low) / 2
    return float(w), 0.0, 0.0, float(h), float(x), float(y)


def _frame_of(paint: ImagePaint, across, node, place) -> tuple:
    """The map from what the numbers of an author's picture count in to where it lies: units about a point, or by `sized`
    the width that covers a box, or a box's own two sides. `place` takes that where to `node`'s own coordinates."""
    at, sized = paint.at, paint.sized
    if at is not None and sized == "units":
        return (1.0, 0.0, 0.0, 1.0, *at)
    w, _, _, h, x, y = outline_box(node, place) if across is None else _box_of(across)
    x, y = at or (x, y)
    if sized == "units":
        return (1.0, 0.0, 0.0, 1.0, x, y)
    if sized == "cover":
        w = h = max(w, h * paint.ratio)
    if not (w > 0 and h > 0):
        raise ValueError(f"a picture that covers {_named(node)}, which has no width or no height: say width= or height=")
    return (2 * w, 0.0, 0.0, 2 * h, x, y)


class Sheet(InScene):
    """Where an author's picture lies that has a place in the scene: about the middle of `across`, or `at` a point."""

    _says = "picture with at= or across=", "leave them out, and it lies about the middle of its shape"

    def __init__(self, paint: ImagePaint, moved=None, base=None, across=None, way=None):
        super().__init__(paint.across if across is None else across, moved, base, way)
        self.paint = paint

    def frame(self, node, place) -> tuple:
        return _frame_of(self.paint, self.across, node, place)

    def _like(self, across, moved=None, base=None, way=None) -> Sheet:
        return Sheet(self.paint, moved, base, across, way)


# -- a paint that goes with its shape --------------------------------------------------------------------------------
class OnShape:
    """Where a paint lies that goes with its shape: a gradient across the shape's own box, as that was when the shape was
    given it, or an author's picture (`paint`) about the middle. `way` (3 x 2) says where its right and its up have come
    to lie in the coordinates of the path's points; None: they are the picture's. A turn before the timeline goes into the
    points of a path, and with `goes` the paint takes the same way, as it does when a play turns the shape.

    A picture has the size that it is said to have as the shape stands when it is given, and goes with the shape from there, as when a play
    changes how large that is: `size` is how long a unit of it is, along its right and its up, in the coordinates of the points,
    and once those have gone through anything `way` says it too."""

    def __init__(self, way=None, paint: ImagePaint | None = None, size=1.0):
        self.way, self.paint, self.size = way, paint, size

    @classmethod
    def laid(cls, node, paint: ImagePaint) -> OnShape:
        """Upright on `node` as that stands, a unit of it one of the scene."""
        return cls(paint=paint, size=1.0 / _lengths(_owners(node) @ np.eye(3)[:, :2]))

    def __call__(self, node) -> tuple:
        way = np.eye(2) * self.size if self.way is None else self.way[:2]
        place = (*way.T.reshape(-1).tolist(), 0.0, 0.0)
        if self.paint is not None:
            return _through(place, _frame_of(self.paint, None, node, place))
        if not isinstance(node, Path) and node.__dict__.get("bent") is None:
            raise NotImplementedError(f"a gradient on {_named(node)}, whose outline follows values, and which numbers turned out of "
                                      "the picture's plane: turn it by a value, `x.rotate(turn.value, axis=...)`, or give it the "
                                      "gradient after the turn")
        whole = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)
        if abs(np.linalg.det(way)) < 1e-6 * np.abs(way).max() ** 2:
            return whole  # seen from its side

        def shares(box) -> tuple:  # a side of nothing is as long as the other
            w, _, _, h, x, y = box
            w, h = (v if v > 1e-9 * max(w, h) else max(w, h) or 1.0 for v in (w, h))
            return 2 * w, 0.0, 0.0, 2 * h, x - w, y - h

        return _through(_inverse(shares(outline_box(node, whole))), _through(place, shares(outline_box(node, place))))

    def goes(self, points: np.ndarray, L: np.ndarray) -> OnShape:
        """After the `points` that it lies on went through `L`."""
        way = L @ (_upright(points) * self.size if self.way is None else self.way)
        (a, b), (c, d), depth = way
        near = 1e-12 * np.abs(way).max()
        level = np.abs(depth).max() <= near
        upright = self.paint is None and abs(b) <= near and abs(c) <= near and (level and min(a, d) >= 0 or min(a, d) > near)
        return OnShape(None if upright else way, self.paint)


def _lengths(way: np.ndarray) -> np.ndarray:
    """How long the first of two directions is, and how far the second goes off it."""
    a, b = way.T
    n = float(np.linalg.norm(a)) or 1.0
    return np.array([n, float(np.linalg.norm(b - a * (a @ b) / n ** 2)) or 1.0])


def _owners(node) -> np.ndarray:
    """How `node` and its owners turn, lean and size what it draws, before the timeline; what follows a value does not."""
    from palladion.mobject.frame import linear_of
    from palladion.rig.reads import is_scene

    out, n = np.eye(3), node
    while n is not None and not is_scene(n):
        L = linear_of(n)
        if not any(isinstance(v, Expr) for v in L.flat):
            out = L.astype(float) @ out
        n = n.parent
    return out


def _upright(points: np.ndarray) -> np.ndarray:
    """The `way` of a paint that is upright in the picture, on a path whose `points` lie in some plane."""
    from palladion.mobject.vmobject import _flat

    out = np.eye(3)[:, :2]
    if points.dtype != object and np.any(points[:, 2]) and (flat := _flat(points)) is not None:
        x, y, z = flat[1][:, 2]
        if z < 1e-9:  # seen from its side
            return flat[1][:, :2]
        out[2] = -x / z, -y / z
    return out


_MADE = [0]  # > 0 while a shape is made, whose turns are how it is made


@contextlib.contextmanager
def making():
    """Turns by which a class makes its shape (a brace to its side, a tip along its line), no edit of an author's: a
    paint stays as it lies."""
    _MADE[0] += 1
    try:
        yield
    finally:
        _MADE[0] -= 1


def _goes(use: PaintUse | None) -> bool:
    """Whether a paint goes with its shape."""
    return use is not None and (use.unit == "box" and use.place is None or isinstance(use.place, OnShape))


def goes_along(node) -> bool:
    """Whether `node` is painted with what goes with its shape. A list of colours has a direction of its own, which a turn
    turns; as an edit has it, it lies upright in the shape's box."""
    return any(_goes(use := paint_of(node, part)) and not vars(use.node).get("along_sheen") for part in PARTS)


def go(node, points: np.ndarray, L, edit: bool = True) -> None:
    """Before the `points` of `node`, a path, go through `L`: its gradients and pictures go with them. Where that is no
    `edit`, but what the node held goes into the points or the other way round, every paint stays where it is seen."""
    if edit and _MADE[0]:
        return
    for part in PARTS:
        use = paint_of(node, part)
        if _goes(use) and not (edit and vars(use.node).get("along_sheen")):
            place = (use.place or OnShape()).goes(points, np.asarray(L, dtype=float))
            setattr(node, f"{part}_paint", replace(use, place=place if place.paint or place.way is not None else None))


def lay_anew(node) -> None:
    """For another outline: the paints that went with the one before lie upright on it."""
    for part in PARTS:
        use = paint_of(node, part)
        if use is not None and isinstance(use.place, OnShape):
            setattr(node, f"{part}_paint", replace(use, place=OnShape.laid(node, use.place.paint) if use.place.paint else None))


def lies(node) -> dict:
    """By part, where the paints of `node` that go with it lie."""
    return {part: use.place for part in PARTS if _goes(use := paint_of(node, part))}


def lie(node, places: dict) -> None:
    """Has the paints of `node` lie where those of the same shape did (`lies`)."""
    for part, place in places.items():
        if _goes(use := paint_of(node, part)):
            setattr(node, f"{part}_paint", replace(use, place=place))


def copied(node, copy, memo: dict, shadow: bool) -> None:
    """After `copy` was made of `node`: its gradients lie where they should."""
    for part in PARTS:
        use = paint_of(copy, part)
        if use is not None and isinstance(use.place, InScene):  # one that lies on the shape lies so on the other
            setattr(copy, f"{part}_paint", replace(use, place=use.place.copied(node, memo, shadow)))


def _way(user, paint: Paint) -> tuple | None:
    """The map from the scene to the own coordinates of `user` as it stands, for a paint that goes with it from here; None for one that
    lies across an object, or where it isn't known yet. What a getter gave lies where it lay."""
    if paint.across is not None:
        return None
    of, way, there = getattr(paint, "_lay", (None, None, None))
    if way is not None and of() is user:
        return way
    try:
        back = _inverse(_scene_from_local(user))
    except (NotImplementedError, ValueError):
        return None
    return back if there is None else _through(back, there)


def _use(node, gradient: Paint, user) -> PaintUse:
    if isinstance(gradient, ImagePaint):
        if gradient.at is None and gradient.across is None:
            of, place = getattr(gradient, "_on", (None, None))
            return PaintUse(node, place if place is not None and of() is user else OnShape.laid(user, gradient), "user")
        return PaintUse(node, Sheet(gradient, way=_way(user, gradient)), "user")
    own = gradient.across is None and not gradient.in_scene
    return PaintUse(node, None, "box") if own else PaintUse(node, InScene(gradient.across, way=_way(user, gradient)), "user")


def _lay(node, use: PaintUse, paint: Paint, placed: bool) -> None:
    """Notes on a paint that a getter gives where it lies: it does so again on the same shape, and, `placed` in the scene, on any."""
    if isinstance(use.place, OnShape):
        paint._on = weakref.ref(node), use.place
    if not isinstance(use.place, InScene) or use.place.way is None:
        return
    try:
        there = _through(_scene_from_local(node), use.place.way) if placed else None
    except NotImplementedError:
        there = None
    paint._lay = weakref.ref(node), use.place.way, there


def _outline(points) -> np.ndarray:
    """An outline as numbers, n x 2: what follows a value as that begins; none where that isn't known."""
    if isinstance(points, np.ndarray) and points.dtype != object:
        return points.reshape(-1, 2)
    from palladion.rig.reads import as_it_begins

    try:
        return np.array([as_it_begins(v) if isinstance(v, Expr) else float(v) for v in points]).reshape(-1, 2)
    except (NotImplementedError, ValueError):
        return np.zeros((0, 2))


def carried(node, old, by=None) -> None:
    """The points of `node` were `old` and were moved to where they are: a paint that goes with it (`InScene.way`) goes along, `by` the linear map
    that moved them where they don't tell it, as those of a line. One that is given quite another outline keeps it where it is."""
    uses = [(part, use) for part in PARTS if (use := paint_of(node, part)) is not None and isinstance(use.place, InScene) and use.place.way is not None]
    if not uses or len(old) != len(node.points) or not len(old):
        return
    a, b = _outline(old), _outline(node.points)
    if len(a) != len(b) or not len(a):
        return
    if (m := None if _spans(a) else _known(a, b, by)) is None:  # the points say it themselves but where they are all on one line
        if np.array_equal(a, b):
            return
        m = affine(a, b)
    turned = np.reshape(m[:4], (2, 2))
    if np.abs(turned - np.identity(2)).max() < 1e-12:
        m = (1.0, 0.0, 0.0, 1.0, *(b.mean(0) - a.mean(0)).tolist())
    off, size = np.abs(a @ np.reshape(m[:4], (2, 2)) + m[4:] - b).max(), float(np.ptp(b, axis=0).max())
    if off > .1 * size or abs(np.linalg.det(turned)) < 1e-12:
        return
    for part, use in uses:
        setattr(node, f"{part}_paint", replace(use, place=use.place._like(use.place.across, way=_through(m, use.place.way))))


def _spans(points: np.ndarray) -> bool:
    """Whether they are not all on one line, by which a map is told from another one (`affine`)."""
    s = np.linalg.svd(points - points.mean(0), compute_uv=False)
    return len(s) == 2 and s[1] > 1e-9 * max(s[0], 1e-300)


def _known(a: np.ndarray, b: np.ndarray, by) -> tuple | None:
    """The affine map of the linear part `by` that takes `a` to `b`; None where it isn't known, or something else has moved them."""
    if by is None:
        return None
    from palladion.rig.reads import as_it_begins

    try:
        turn = np.array([[as_it_begins(v) if isinstance(v, Expr) else float(v) for v in row[:2]] for row in np.asarray(by)[:2]]).T
    except (NotImplementedError, ValueError):
        return None
    t = b.mean(0) - a.mean(0) @ turn
    near = 1e-9 * max(1.0, float(np.abs(b).max()), float(np.abs(a).max()))
    return (*turn.reshape(-1).tolist(), *t.tolist()) if np.abs(a @ turn + t - b).max() <= near else None


def _ends(gradient: Gradient) -> tuple:
    """Its two circles where its node has them: a shape's own box runs from 0 to 1 there."""
    if gradient.across is not None or gradient.in_scene:
        return gradient.ends
    return tuple((.5 + .5 * x, .5 + .5 * y, .5 * r) for x, y, r in gradient.ends)


# -- laying one, and reading it back -------------------------------------------------------------------------------
def _values(paint, stops, ends, grain=None) -> list:
    """What the nodes of a gradient hold, as (node, property, components); `grain`: its own, where it is to be said."""
    out = [(paint, "start", tuple(ends[0])), (paint, "end", tuple(ends[1]))]
    if grain is not None:
        out.append((paint, "strength", (grain,)))
    for n, s in zip(paint.stop_list().children, stops, strict=True):
        out += [(n, "offset", (s.at,)), (n, "fill_color", tuple(s.color)), (n, "opacity", (s.opacity,))]
    return out


def remove(node, part: str) -> None:
    use = paint_of(node, part)
    if use is not None:
        if not isinstance(use.node, Shader):
            node.children[:] = [c for c in node.children if c is not use.node]
            use.node.parent = None
        setattr(node, f"{part}_paint", None)


def lay(node, part: str, gradient: Paint, count: int = 0, of: PaintUse | None = None) -> None:
    """Paints the `part` of `node` with `gradient`, written as `count` colours at least: its own from then on, whatever
    painted it before. It lies where `of`, a use of one like it, says, where that is given."""
    if shaded(gradient):
        remove(node, part)
        setattr(node, f"{part}_paint", PaintUse(gradient.node))
        return
    if isinstance(gradient, ImagePaint):
        gradient.on_a_shape()
        remove(node, part)
        paint = gradient.node(pixelated=gradient.pixelated, tinted=gradient.color is not None, wrap=gradient.spread,
                          type_name=f"{part.title()}Image")
        paint.said, paint.claims = gradient, gradient.claims
        node.add(paint)
        paint.translation, (paint.angle,), paint.scale = gradient.moves()
        setattr(node, f"{part}_paint", _use(paint, gradient, node) if of is None else replace(of, node=paint))
        return
    stops = gradient.with_count(max(count, len(gradient.stops)))
    remove(node, part)
    made = [GradientStop() for _ in stops]
    paint = (RadialNode if gradient.radial else LinearNode)(
        StopList(*made), spread=gradient.spread, mix=gradient.mix, premultiplied=True, type_name=f"{part.title()}Gradient")
    paint.along_sheen = gradient.along_sheen
    node.add(paint)
    use = _use(paint, gradient, node) if of is None else replace(of, node=paint)
    setattr(node, f"{part}_paint", use)
    for n, prop, value in _values(paint, stops, _ends(gradient), gradient.grain if gradient.grained() else None):
        setattr(n, prop, value if len(value) > 1 else value[0])


def _base(n, prop: str) -> tuple:
    v = n.base(prop)
    return v if isinstance(v, tuple) else (v,)


def read(node, part: str, value=_base) -> Paint | None:
    """The gradient or an author's picture `node`'s `part` is painted with, each number as `value(node, property)` gives it (their base unless
    said); None where it has none."""
    use = paint_of(node, part)
    if use is not None and isinstance(use.node, Shader):
        return use.node._from
    if _pictured(use):
        paint = use.node
        out = paint.said.moved(value(paint, "translation"), value(paint, "angle")[0], value(paint, "scale"),
                               None if paint.said.color is None else _computed(value(node, f"{part}_color")))
        out.across = use.place.across if isinstance(use.place, Sheet) else None
        _lay(node, use, out, out.at is not None)
        return out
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
                      across, in_scene=not own and across is None, grain=value(paint, "strength")[0] if ever(paint, "strength") else 0.0)
    out.along_sheen = vars(paint).get("along_sheen", False)
    _lay(node, use, out, True)
    return out


def ever(node, prop: str) -> bool:
    """Whether this number of `node` is ever another than 0."""
    v = node.base(prop)
    v = v[0] if isinstance(v, tuple) else v
    return bool(node.clips(prop)) or isinstance(v, Expr) or v != 0


def shaded(paint) -> bool:
    """Whether `paint` is a shader's (`shader.ShaderPaint`)."""
    return isinstance(paint, Paint) and isinstance(getattr(paint, "node", None), Shader)


def fixed(paint) -> bool:
    """Whether a shape has `paint`, a picture or a shader's, from the start on and turns from no colour into it."""
    return isinstance(paint, ImagePaint) or shaded(paint)


def _pictured(use: PaintUse | None) -> bool:
    """Whether `use` is of a picture that an author gave for a colour."""
    return use is not None and isinstance(use.node, ImageNode) and hasattr(use.node, "said")


def given(node, part: str) -> Paint | None:
    """What a getter answers for a colour of `node`: its gradient or picture, None where one colour paints it."""
    got = read(node, part)
    if got is None or fixed(got) or any(isinstance(v, Expr) for v in got._numbers()):
        return got
    if all(s.opacity == 1.0 and tuple(s.color) == tuple(got.stops[0].color) for s in got.stops):
        return None
    return got


def whole(node) -> list:
    """The nodes of the gradient that `node`, one of them, is part of, none where it is of none: what follows a value in
    one of them makes one paint with the rest."""
    while isinstance(node, (GradientStop, StopList)):
        node = node.parent
    if isinstance(node, ImageNode):
        return [node]
    return [node, *node.stop_list().children] if isinstance(node, (LinearNode, RadialNode)) else []


def _frame(gradient: Gradient) -> tuple:
    return gradient.in_scene, None if gradient.across is None else id(gradient.across)


_FADE_IN = "fade in a copy over it, `P.FadeIn(shape.copy().set_fill(paint))`"


def check_pair(node, a: Paint, b: Paint) -> None:
    """Refuses to turn `a` into `b` on `node` where no one gradient, or one picture, is both."""
    who = _named(node)
    if isinstance(a, ImagePaint) and isinstance(b, ImagePaint):
        if (why := a.differs(b)) is not None:
            raise NotImplementedError(f"{a!r} does not turn into {b!r} on {who}: they {why}. For another picture, {_FADE_IN}")
        return
    if shaded(a) and a is b:
        return
    if fixed(a) or fixed(b):
        raise NotImplementedError(f"{a!r} does not turn into {b!r} on {who}: {_FADE_IN}")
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


def _tinted(node, part: str, paint) -> bool:
    """Is it a shadow's picture that paints it, which has one colour? Another paint for it is refused."""
    use = paint_of(node, part)
    if use is None or not isinstance(use.node, SoftPicture) or not use.node.tinted:
        return False
    if isinstance(paint, Paint):
        raise NotImplementedError(f"a shadow has one colour, not {paint!r}")
    return True


def put(node, part: str, paint) -> None:
    """The base of `node`'s `part`: a gradient, a picture or a colour, laid so that it can turn into all that `expect` noted."""
    if _tinted(node, part, paint):
        return None
    own = [paint] if isinstance(paint, Paint) else []
    every = own + [g for _, g in _LATER.get(node, {}).get(part, [])]
    if not every:
        return remove(node, part)
    for g in every[1:]:
        check_pair(node, every[0], g)
    if fixed(every[0]):
        if not own:
            raise NotImplementedError(f"{_named(node)} has a colour now, which does not turn into {every[0]!r}, as an "
                                      f"animation made before says: {_FADE_IN}")
        return lay(node, part, paint)
    lay(node, part, as_gradient(paint, every[0]), max(len(g.stops) for g in every))


def listed(node, part: str) -> Gradient | None:
    """The gradient that Manim's list of colours made of the `part`, which the sheen's direction turns."""
    got = given(node, part)
    return got if isinstance(got, Gradient) and got.along_sheen else None


def expect(node, part: str, gradient, line: int) -> None:
    """An animation made at `line` (its `_made_seq`) will paint the `part` of `node` with `gradient`, or a picture or a
    colour."""
    if _tinted(node, part, gradient):
        return
    now, use = given(node, part), paint_of(node, part)
    if fixed(now) or fixed(gradient):
        if not (isinstance(now, Paint) and isinstance(gradient, Paint)):
            a, b = (repr(p) if isinstance(p, Paint) else "a colour" for p in (now, gradient))
            raise NotImplementedError(f"{a} does not turn into {b} on {_named(node)}: {_FADE_IN}" + (
                "" if now is None or shaded(now) or now.color is None else ". Its ink changes by the same paint in another, `P.ImagePaint(same, color=...)`"))
        check_pair(node, now, gradient)
    if not isinstance(gradient, Gradient) and not isinstance(gradient, ImagePaint):  # a shader's: the same one, which is there
        return
    later = _LATER.setdefault(node, {}).setdefault(part, [])
    if any(gradient is g for _, g in later):
        return
    later.append((line, gradient))
    if isinstance(gradient, ImagePaint):
        return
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
    if isinstance(paint, ImagePaint) and _pictured(use):
        return list(zip([use.node] * 3, ("translation", "angle", "scale"), paint.moves()))
    if use is None or not isinstance(use.node, (LinearNode, RadialNode)):  # an image stays itself under any colour
        return []
    stops = use.node.stop_list().children
    if not isinstance(paint, Gradient):  # its colours become one; places and ends stay
        return [x for n in stops for x in ((n, "fill_color", tuple(paint)), (n, "opacity", (1.0,)))]
    grained = paint.grained() or ever(use.node, "strength")
    return _values(use.node, paint.with_count(len(stops)), _ends(paint), paint.grain if grained else None)


def turning(node, part: str, paint, r_of):
    """How the corner of a picture goes while it turns to `paint` about its middle: a clip's value, from the progress and
    where the corner is. None where it doesn't turn, or no picture paints it."""
    use = paint_of(node, part)
    if not (isinstance(paint, ImagePaint) and _pictured(use)):
        return None
    n = use.node
    (own,) = _base(n, "angle")
    if not (n.clips("angle") or isinstance(own, Expr) or isinstance(paint.angle, Expr)) and own == paint.angle:
        return None
    (a0,), s0 = (tuple(n.read(prop, k, captured=True) for k in range(len(_base(n, prop)))) for prop in ("angle", "scale"))

    def value(p, cur):
        r = r_of(p)
        toward = lambda start, end: [a + r * (b - a) for a, b in zip(start, end)]  # noqa: E731
        return corner(toward(slid(cur, a0, s0), paint.offset), a0 + r * (paint.angle - a0), toward(s0, paint.scale))

    return value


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
    others = [n for n in ends if n is not None and n is not node]
    uses = [paint_of(n, part) for n in (node, *others)]
    if all(u is not None and isinstance(u.node, Shader) for u in uses) and len({id(u.node) for u in uses}) == 1:
        return  # one shader paints them all, before and after
    if others and any((use := paint_of(n, part)) is not None and not isinstance(use.node, (LinearNode, RadialNode))
                      for n in (node, *others)):
        raise NotImplementedError(f"{who}: one of its shapes is painted with a picture or by a shader, which does not turn into another "
                                  "shape's paint: take the two over as one shape, as_one=True, or fade from one to the other, `P.FadeTransform(a, b)`")
    found = [g for n in others if (g := _by(n, part, line)) is not None]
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


def grow(node, part: str, count: int) -> None:
    """Writes the gradient of `node`'s `part`, which no animation has a clip on yet, as `count` colours that paint the same."""
    lay(node, part, read(node, part), count, paint_of(node, part))


def now(n, prop: str) -> tuple:
    """What a node holds: the number it was given, or a read of what the timeline makes of it."""
    base = _base(n, prop)
    if not n.clips(prop) and not any(isinstance(v, Expr) for v in base):
        return base
    return tuple(n.read(prop, k) for k in range(len(base)))


def _as_seen(node, part: str, gradient: Gradient) -> Gradient:
    """A gradient of `node` that went along with a turn of its points (`OnShape`), as one in the upright box of these: a
    linear one is the same picture, a radial one as near as two circles come to it."""
    use = paint_of(node, part)
    return _through_map(gradient, use.placed(node)) if isinstance(use.place, OnShape) else gradient


def _through_map(gradient: Gradient, m) -> Gradient:
    """A gradient of a shape's own box, whose picture the map `m` of that box takes elsewhere, as one of the box again."""
    a, b, c, d, _, _ = m
    at = [_through(m, (1.0, 0.0, 0.0, 1.0, x, y))[4:] for x, y, _ in _ends(gradient)]
    if gradient.radial:
        ends = [(*p, r * abs(a * d - b * c) ** .5) for p, (_, _, r) in zip(at, _ends(gradient))]
    else:  # its colours lie across its way, which a lean does not keep so
        (x, y, _), (z, w, _) = _ends(gradient)
        p, q, r, s, _, _ = _inverse(m)
        x, y = z - x, w - y
        u, v = p * x + q * y, r * x + s * y
        k = (x * x + y * y) / (u * u + v * v)
        ends = [(*at[0], 0.0), (at[0][0] + k * u, at[0][1] + k * v, 0.0)]
    return gradient_of(gradient.radial, gradient.stops, tuple((2 * x - 1, 2 * y - 1, 2 * r) for x, y, r in ends),
                       gradient.mix, gradient.spread, None, in_scene=False, grain=gradient.grain)


def _turned(n, node, part: str, gradient: Gradient) -> Gradient:
    """A gradient of `n`'s own box as `node` paints what it draws with it: it turns, leans and mirrors with `n`, to the quarter
    turn exactly, and near it between."""
    def turns(n) -> bool:
        while n is not None:
            if any(n.clips(p) for p in LINEAR) or not n.is_unturned():
                return True
            n = n.parent
        return False

    gradient = _as_seen(n, part, gradient)
    if turns(n) or turns(node):
        (a, b, c, d), (p, q, r, s) = ([x.read_world(k, captured=True) for k in (0, 1, 4, 5)] for x in (n, node))
        det = p * s - q * r
        there = X.where(abs(det) > 0, 1.0, 0.0)  # else next to nothing is drawn, which has no way
        det = X.where(there > 0, det, 1.0)
        a, b, c, d = ((s * a - r * b) / det, (p * b - q * a) / det, (s * c - r * d) / det, (p * d - q * c) / det)
        wide, high = (a * a + b * b) ** .5, (c * c + d * d) ** .5
        there = there * wide * high > 0
        a, b, c, d = (X.where(there, v / X.where(there, size, 1.0), own) for v, size, own in (
            (a, wide, 1.0), (b, wide, 0.0), (c, high, 0.0), (d, high, 1.0)))
        gradient = _through_map(gradient, (a, b, c, d, .5 - .5 * (a + c), .5 - .5 * (b + d)))
    use = paint_of(node, part)  # what `node` is painted with went along with a turn of its points, as all it draws does
    return _through_map(gradient, _inverse(use.placed(node))) if isinstance(use.place, OnShape) else gradient


def ends(node, part: str, source, target, value) -> list:
    """For each number of the gradient of `node`, which draws a change of shape, `(its node, property, components at the
    source, at the target)`, as the change begins; `source` and `target` are leaves, colours, or None: the node's own.
    `value(node, property)` gives what a node holds then."""
    use = paint_of(node, part)
    if use is None or not isinstance(use.node, (LinearNode, RadialNode)):  # its own picture, which stays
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
            g = _turned(n, node, part, g)
        sides.append(g)
    grained = like.grained() or any(g is not None and g.grained() for g in sides)
    sides = [None if g is None else [v for *_, v in _values(use.node, g.with_count(len(like.stops)), _ends(g), g.grain if grained else None)]
             for g in sides]
    return [(n, prop, *(None if side is None else side[k] for side in sides))
            for k, (n, prop, _) in enumerate(_values(use.node, like.stops, _ends(like), like.grain if grained else None))]


def carry(source, to, value=now) -> None:
    """Paints `to` with the gradients of `source`, as they are and as they change: beside its colours, which hold only
    what lies in the middle of one."""
    for part in PARTS:
        gradient = read(source, part, value)
        if gradient is None or not takes_gradients(to):
            remove(to, part)
        else:
            lay(to, part, gradient)
    lie(to, lies(source))


def between(to, first, last, share) -> None:
    """Paints `to` with what lies `share` of the way from the gradients of `first` to those of `last`."""
    for part in PARTS:
        ends = [_as_seen(n, part, g) if isinstance(g := read(n, part, now), Gradient) else g for n in (first, last)]
        some = [g for g in ends if g is not None]
        if not some:
            continue
        if len(some) == 2:
            check_pair(to, *some)
        if fixed(some[0]):
            if len(some) < 2 or some[0] != some[1]:
                raise NotImplementedError(f"{some[0]!r} on a shape between two that are not painted alike: give both the same")
            lay(to, part, some[0])
            continue
        a, b = (as_gradient(_computed(now(n, f"{part}_color")), some[0]) if g is None else g
                for n, g in zip((first, last), ends, strict=True))
        count = max(len(a.stops), len(b.stops))
        lay(to, part, some[0], count)
        node = paint_of(to, part).node
        grained = a.grained() or b.grained()
        for (n, prop, x), (_, _, y) in zip(*(_values(node, g.with_count(count), _ends(g), g.grain if grained else None)
                                             for g in (a, b)), strict=True):
            v = tuple(p + share * (q - p) for p, q in zip(x, y, strict=True))
            setattr(n, prop, v if len(v) > 1 else v[0])


class Part(Tracker):
    """A value that says something of how the node it lies below looks: no value of the author's."""

    takes_over = False


class LightPart(Part):
    """Red and green, or blue, or the strength, of the light that the surface it lies below gives (`three_d/emission.py`)."""


class SharePart(Part):
    """The two shares of the curve it lies below between which that is there (`three_d/lines.py`)."""


def lights(node) -> list:
    """The three values that a surface's light is the product of, or none while it is numbers."""
    return [c for c in node.children if isinstance(c, LightPart)]


def share_part(node) -> SharePart | None:
    return next((c for c in node.children if isinstance(c, SharePart)), None)


def parts_below(node) -> list:
    """Its `Part`s, in one order."""
    share = share_part(node)
    return lights(node) + ([] if share is None else [share])


def nodes_of(node, parts=PARTS) -> list:
    """The nodes of `node`'s gradients, and an author's pictures, that a clip may write, and the values that say how it looks (`Part`)."""
    out = []
    for part in parts:
        use = paint_of(node, part)
        if use is not None and isinstance(use.node, (LinearNode, RadialNode)):
            out += [use.node, *use.node.stop_list().children]
        elif _pictured(use):
            out.append(use.node)
    return out + parts_below(node)


def part_with(node, inner) -> str:
    """The part of `node` that `inner`, a node of one of its gradients, paints."""
    return next(p for p in PARTS if any(n is inner for n in nodes_of(node, (p,))))


def light_with(node, inner) -> tuple | None:
    """What `inner`, one of `lights(node)`, says of the light of `node`: the word, and which numbers of its."""
    at = next((i for i, n in enumerate(lights(node)) if n is inner), None)
    return None if at is None else (("emission", {0, 1}), ("emission", {2}), ("emission_strength", {0}))[at]


def as_said(node, prop: str) -> tuple:
    """`node` and its `prop` as an author says them: a value of a surface's light is that surface's `emission`, and how much there
    is of a curve in space is that curve's."""
    if isinstance(node, Part) and node.parent is not None:
        return node.parent, light_with(node.parent, node)[0] if isinstance(node, LightPart) else "pointwise_become_partial"
    return node, prop


def alike_below(node, other) -> None:
    """Gives `node`, a copy of `other`, the `Part`s that an animation has found the other since."""
    if lights(other):
        from palladion.three_d.emission import like

        like(node, other)
    if share_part(other) is not None:
        from palladion.three_d.lines import divide

        divide(node)


def alike(node, other) -> None:
    """Gives `node`, a copy of `other` made before an animation found it another gradient, as many colours, and the
    values below it that an animation has found the other."""
    alike_below(node, other)
    for part in PARTS:
        like, now = read(other, part), read(node, part)
        if isinstance(like, Gradient) and (now is None or len(now.stops) != len(like.stops)):
            use = None if now is None else paint_of(node, part)
            lay(node, part, as_gradient(_computed(node.base(f"{part}_color")), like) if now is None else now,
                len(like.stops), use)


def middle(gradient: Paint):
    """The colour in the middle of `gradient`: the first that is numbers, where its places or colours follow a value. A
    picture's is the one it paints in, or its mean, and a shader's the first that it is given."""
    if shaded(gradient):
        return gradient._middle() or Color([.5, .5, .5])
    if isinstance(gradient, ImagePaint):
        if gradient.color is not None:
            return gradient.color
        pixels = gradient.known()
        weights = pixels[:, :, 3].astype(float)
        mean = np.einsum("ijk,ij->k", pixels[:, :, :3].astype(float), weights) / max(weights.sum(), 1.0)
        return Color([float(v) / 255 for v in mean])
    stops = gradient.stops
    if not any(isinstance(x, Expr) for x in gradient._numbers()):
        for a, b in zip(stops, stops[1:]):
            if a.at <= .5 <= b.at and a.at < b.at:
                return gradient._between(a, b, (.5 - a.at) / (b.at - a.at)).color
    fixed = [s.color for s in stops if not any(isinstance(c, Expr) for c in s.color)]
    return fixed[0] if fixed else _computed(np.zeros(3))
