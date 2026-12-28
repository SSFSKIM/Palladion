"""The parts of a figure on the SDK: what a joint carries whole, a plain limb, and outlines that bend.

A drawing that bends keeps its node, its paint and its place in the picture's tree: its outline is made a core `LinearPath` in
place (`bent`), a constant matrix times the values of whatever bends it."""

from __future__ import annotations

import math
import weakref
from typing import Callable, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Group as GroupNode
from palladion.core import PLACING, LinearPath, Path
from palladion.core.linear import AT_REST, moving, outline_columns
from palladion.ir import schema_fb as fb
from palladion.mobject.frame import add
from palladion.mobject.handle import Mobject
from palladion.mobject.layer import Layer
from palladion.mobject.membership import _PROBE, _affine, owner_of
from palladion.mobject.owner import Owner
from palladion.mobject.picture import ImageMobject
from palladion.mobject.values import fold
from palladion.mobject.vmobject import VMobject

from .bend import Bendable, as_drawn, cubics, four_of, widths_cut
from .chain import Chain, outline
from .net import FULL
from .reads import NONE3, both, leaves_of, now, otherwise
from .sheet import ANY
from .skeleton import SIDES


def as_it_goes(self, h, dst, src_side: tuple, dst_side: tuple) -> tuple:
    """`Layer._as_it_goes` for a figure that goes by a value. A part that joins it stays where it is seen at this line of the script, and goes with
    it from there. One that was placed by the figure as it goes, `P.Dot(girl["right hand"].get_center())`, has the value's way in its place
    already: it lies on the figure where it stands there."""
    from palladion.ir.diagnostics import DiagnosticError

    (S, s), (D, d) = src_side, dst_side
    figure = self._joint.rig if isinstance(self, Carried) else self
    order = "put it on the figure before that goes by a value: `figure.add(part, on=...)`, then `figure.shift(...)`"
    mine = leaves_of(_places(h)) if dst is self else ()
    shared = [e for e in leaves_of([*D.flat, *d]) if e in mine]
    try:
        both_sides = now([*S.flat, *s, *D.flat, *d], f"where {figure!r} is")
        if not shared:  # it may have a way of its own besides
            sides = both_sides.reshape(2, 12)
            return sides[0, :9].reshape(3, 3), sides[1, :9].reshape(3, 3), (sides[0, 9:] - sides[1, 9:]).tolist()
        points = [add(v, 0.0 if o is None else o) for c in h._carriers() for a, off in c._scene_groups(True)
                  for row in (a if np.asarray(a).dtype == object else a[:1]) for v, o in zip(row, off)]
        seen = [(np.linalg.inv(m[:9].reshape(3, 3)) @ (p.reshape(-1, 3) - m[9:12]).T) for m, p in
                ((row[:12], row[12:]) for row in otherwise([*D.flat, *d, *points], shared, f"where {h!r} is"))]
    except DiagnosticError as e:
        raise ValueError(f"{h!r} can't join or leave {figure!r} here and stay where it is seen, for where that is isn't known at this line: {order} ({e})") from None
    if any(np.abs(p - seen[0]).max(initial=0) > 1e-6 * (1 + np.abs(seen[0]).max(initial=0)) for p in seen[1:]):
        raise ValueError(f"{h!r} goes by the same value as {figure!r}, but another way, so it has no place on the figure: {order}")
    if S.dtype == object or D.dtype == object:
        raise ValueError(f"{h!r} is placed by {figure!r}, which is turned or sized by a value: {order}")
    return S, D, [add(a, -b) for a, b in zip(s, d)]


def _places(h) -> list:
    """The expressions by which an object, and all it holds, has its place, its turn, its size and its points."""
    from palladion.timeline.presence import _subtree

    out = []
    for n in _subtree(h.node):
        out += [v for name in PLACING for v in np.atleast_1d(np.array(n.base(name), dtype=object))]
        if n.__dict__.get("bent") is None and isinstance(points := getattr(n, "points", None), tuple):  # what bends does so in the object itself
            out += points
    return out


class Carried(Owner):
    """What lies on a point of a figure and goes with it, whole. What joins it stays where it is seen. `M`, `t`: the map to the
    figure's coordinates from those of what holds it, where it lies inside a picture of its own size and place."""

    KEEPS_MEMBERS_PLACED = PLACES_ITSELF = True
    _members_moving, _between, _as_it_goes = Layer._members_moving, Layer._between, as_it_goes

    def __init__(self, joint, M: np.ndarray | None = None, t: np.ndarray | None = None):
        M, t = np.eye(2) if M is None else M, np.zeros(2) if t is None else t
        size = M.T @ M
        if abs(size[0, 1]) > 1e-6 * size[0, 0] or abs(size[1, 1] - size[0, 0]) > 1e-6 * size[0, 0]:
            raise ValueError(f"a part of a picture that is stretched one way can't turn with {joint!r}: size the picture evenly")
        self._joint, self._Mi, self._t = joint, np.linalg.inv(M), np.asarray(t, float)
        self._turns = 1.0 if np.linalg.det(M) > 0 else -1.0
        node = GroupNode(type_name="OnJoint")
        super().__init__(node)
        node.translation = (*self._at(*(joint.node.read("translation", i) for i in (0, 1))), 0.0)
        node.angle = joint.node.read("angle") if self._turns > 0 else -joint.node.read("angle")
        self.alike, self._over = True, None  # whether it is seen turned over from the figure's other side, and the value that says when: 1, or -1 where it is

    def goes_over(self, over, put: Callable) -> None:
        """Is seen as in a mirror, about its joint, while a value is -1."""
        self._over = over
        put(self.node, "scale", (over.node.read("value", 0), 1.0, 1.0))

    def _at(self, x, y) -> tuple:
        (a, b), (c, d) = self._Mi.tolist()
        x, y = (v - o if o else v for v, o in zip((x, y), self._t.tolist()))
        return ((x if a == 1 else a * x) + b * y if b else x if a == 1 else a * x, c * x + d * y if c else y if d == 1 else d * y)

    def _member_groups(self, member, groups: list) -> list:
        x, y, a = self._joint._where_now()
        c, s = math.cos(a), self._turns * math.sin(a)
        M, t = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1.0]]), np.array([*self._at(x, y), 0.0])
        if self._over is not None:
            M[:, 0] *= float(now([self._over.node.base("value")[0]], f"to which side {self._joint!r} is turned")[0])
        out = []
        for pts, off in groups:
            if any(o is not None for o in off) or np.asarray(pts).dtype == object:  # it goes by a value of its own besides
                return super()._member_groups(member, groups)
            out.append((np.asarray(pts, float) @ M.T + t, NONE3))
        return out


class Limb(VMobject):
    """A plain limb: `width` across it at even places along its chain, smooth between them, with round ends. It has its shape
    once it is on a chain, `girl.add(P.Limb(width=(.34, .27, .2), color=NAVY), on="left leg")`."""

    def __init__(self, width: float | Sequence[float] = .3, *, color=None, at: Sequence[float] | None = None, ends=(True, True),
                 fill_opacity=1.0, stroke_width=0.0, **kwargs):
        self.limb_width, self.limb_at, self.limb_ends = width, at, ends
        super().__init__(color=color, fill_opacity=fill_opacity, stroke_width=stroke_width, **kwargs)

    def _along(self, chain: Chain, M: np.ndarray, t: np.ndarray) -> None:
        """Takes its shape along the chain of the figure whose coordinates `M`, `t` make of its own."""
        verbs, points = outline(chain, self.limb_width, at=self.limb_at, ends=self.limb_ends)
        cubic, pen = [], None
        for v, p in _curves(verbs, points):
            if v == fb.PathVerb.MoveTo:
                pen = p[0]
            else:
                a = pen
                b, c, d = p if v == fb.PathVerb.CubicTo else (a + (p[0] - a) / 3, a + (p[0] - a) * 2 / 3, p[0])
                cubic += [a, b, c, d]
                pen = d
        cubic = np.array(cubic)
        if t.any() or not np.array_equal(M, np.eye(2)):
            cubic = (cubic - t) @ np.linalg.inv(M).T
        self._set_points(np.c_[cubic, np.zeros(len(cubic))])


def _curves(verbs, points):
    i, takes = 0, {fb.PathVerb.MoveTo: 1, fb.PathVerb.LineTo: 1, fb.PathVerb.QuadTo: 2, fb.PathVerb.CubicTo: 3}
    for v in verbs:
        if v != fb.PathVerb.Close:
            yield v, np.asarray(points[i:i + takes[v]], float)
            i += takes[v]


class Bent:
    """What bends an outline: `by`, a figure or a set of drawings, which says where the outline's points are at a line of the
    script (`_posed`), by the name `how` it keeps the outline's way of bending under; the map from the outline's own
    coordinates to those of `by`; and the `shape` it was cut in, once it is bent (`bend`)."""

    def __init__(self, by, how, M: np.ndarray, t: np.ndarray, shape: Bendable | None = None):
        self.by, self.how, self.M, self.t, self.shape = weakref.ref(by), how, M, t, shape

    def to(self, by) -> "Bent":
        return Bent(by, self.how, self.M, self.t, self.shape)

    def posed(self, path: VMobject) -> np.ndarray:
        """The path's points at this line, in the path's own coordinates."""
        out, by = np.array(path._pts, dtype=float), self.by()
        if (moved := by._moved(path)) is not None:
            out[:, :2] += moved
        else:
            p = by._posed(self.how, out[:, :2] @ self.M.T + self.t, path)
            out[:, :2] = (p - self.t) @ np.linalg.inv(self.M).T
        return out

    def film(self, path: VMobject) -> tuple[np.ndarray, np.ndarray]:
        """The path's outline as the film draws it, cut to bend: where its points were drawn, and how far each has gone at this line, in the path's own
        coordinates."""
        self.by()._settle()
        (outline, _), *terms = path.node.terms
        outline = np.asarray(outline, float)
        return outline, sum((np.asarray(m, float) @ now(values, f"where {path!r} is").reshape(-1, 2) for m, values in terms), np.zeros_like(outline))

    def goes(self, path: VMobject) -> np.ndarray:
        """How far the points that the path was drawn by have gone, so that its curves are where the film has them."""
        return as_drawn(path._pts[:, :2], self.shape, *self.film(path))

    def seen(self, path: VMobject) -> np.ndarray:
        """All curves of `film`, as control points: what a box is read of, for a side that was drawn as one curve bends between its ends too."""
        outline, goes = self.film(path)
        out = (outline + goes)[four_of(path.node.verbs)]
        return np.c_[out, np.zeros(len(out))]


def taken_out(m, but: Mobject | None = None) -> None:
    """Takes a part out of the picture it is in, unless that is `but`: it stays where it is seen."""
    top = owner_of(m) if isinstance(m, Mobject) and m.node is not None else None
    if top is None or top is but:
        return
    if (holder := next((h for h in top.get_family() if any(q is m for q in h._submobjects)), None)) is not None:
        holder.remove(m)


def outlines(part: Mobject) -> list[VMobject]:
    """The paths of a part, back to front, each a plain outline or something refused in `bend`."""
    return [h for h in part.get_family() if h.node is not None and h._has_own_points() and not h._owns_members()]


class NoOutline(TypeError):
    """What has no outline that stands still on its figure, as all has that bends."""


def outline_of(path: VMobject) -> tuple[np.ndarray, np.ndarray]:
    """A path's verbs and points, in its own coordinates."""
    if getattr(path, "_expression_path", False):
        raise NoOutline(f"{path!r} can't bend: its points go by values. Draw it from plain places, before the figure goes by a value, or put it on a "
                        "joint, which carries it whole")
    if type(path.node) is not Path or not isinstance(path, VMobject):
        raise NoOutline(f"{path!r} can't bend: its outline is no plain path. Put it on a joint, which carries it whole")
    if isinstance(path, ImageMobject):
        path._hug()
    path._fold()
    return np.asarray(path.node.verbs), np.asarray(path.node.points, float).reshape(-1, 2)


#: How many places along a curve tell where it goes.
AT = 9


def all_along(verbs, points) -> np.ndarray:
    """Places all along an outline, `AT` to each of its curves, the ends of it among them."""
    t = np.linspace(0, 1, AT)[:, None]
    by = np.stack([(1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3])
    return np.concatenate([np.einsum("ktj,nkd->ntd", by, c).reshape(-1, 2) for c, _ in cubics(verbs, points)] or [np.zeros((0, 2))])


def half_stroke(path: VMobject, widths) -> float:
    """How far the stroke of a path goes to either side of it, in units of the scene, `widths` its widths at its points if they differ; 0 where
    it has none, or one whose width follows a value."""
    node = path.node
    wide, seen = fold(node.base("stroke_width")), fold(node.base("stroke_opacity"))
    if isinstance(wide, X.Expr) or not isinstance(seen, X.Expr) and seen <= 0:
        return 0.0
    return .5 * float(wide) * (1.0 if widths is None else float(np.max(widths, initial=0.0)))


def edge_of(path: VMobject, M: np.ndarray, t: np.ndarray) -> np.ndarray | None:
    """Where the pixels of a picture begin to be whole, for its outline goes a little away from what is painted; None of what is no picture. `M`,
    `t`: the map from its own coordinates."""
    use = path.node.fill_paint
    if not isinstance(path, ImageMobject) or use is None or not isinstance(use.place, tuple):
        return None
    whole = np.pad(use.node.pixels[:, :, 3] >= FULL * 255, 1)
    inner = whole[1:-1, 1:-1] & ~(whole[:-2, 1:-1] & whole[2:, 1:-1] & whole[1:-1, :-2] & whole[1:-1, 2:])
    y, x = np.nonzero(inner)
    h, w = inner.shape
    at = np.c_[(x + .5) / w, 1 - (y + .5) / h] @ np.reshape(use.place[:4], (2, 2)) + use.place[4:]
    return at[::max(1, len(at) // 4000)] @ M.T + t if len(at) else None


def map_of(part: Mobject, top, own: bool = True, number: Callable | None = None) -> tuple[np.ndarray, np.ndarray]:
    """From a part's own coordinates to those of the owner `top` it is in; not `own`: from those of what holds it. `number`: how the
    values are read that a part has of its own."""
    from palladion.mobject.frame import Frame

    groups, h = [(_PROBE.copy(), NONE3)], part
    if own:
        groups = Frame(part.node).map_groups(groups)
    while (o := owner_of(h)) is not None and o is not top:
        groups, h = o._member_groups(h, groups), o
    (a, off), = groups
    A, b = _affine(a, off)
    numbers = [fold(v) for v in (*np.asarray(A)[:2, :2].flat, *b[:2])]
    if any(isinstance(v, X.Expr) for v in numbers):  # placed by a figure that goes by a value, it stands still on that (`as_it_goes`)
        given = numbers
        numbers, *others = otherwise(numbers, leaves_of(numbers), f"where {part!r} lies")
        if goes := any(np.abs(v - numbers).max() > 1e-6 * (1 + np.abs(numbers).max()) for v in others):
            numbers = given if number is None else [number(v) if isinstance(v, X.Expr) else v for v in given]
        if goes and number is None:
            raise NoOutline(f"{part!r} goes by a value of its own, and what bends lies still on its figure: put it on a joint, which carries it whole, "
                            "or bend it by marks that go by the value, `figure[\"hem\"].shift(...)`")
    numbers = np.array(numbers, float)
    return numbers[:4].reshape(2, 2), numbers[4:]


def part_called(art: Mobject, name: str) -> Mobject | None:
    """The part of a picture that is called so; a file's id has a hyphen for the space in "left arm"."""
    from palladion.mobject.names import element, walk

    for called in (name, name.replace(" ", "-"), name.replace(" ", "_")):
        for m, _ in walk(art):
            if (e := element(m)) is not None and called in (e.id, e.label):
                return m
    return None


def dots(layer: Mobject, art: Mobject | None) -> dict[str, tuple[float, float]]:
    """The places of the dots in a layer of a drawing, by their names; the layer is then no part of the picture."""
    from palladion.mobject.names import element

    out = {}
    for m in layer._submobjects:
        e = element(m)
        name = None if e is None else e.label or e.id
        if name is None:
            raise ValueError(f"{m!r} in {layer!r} has no name: name each dot of the layer")
        side, _, rest = name.replace("_", "-").partition("-")
        out[f"{side} {rest}" if side in SIDES and rest else name] = tuple(map(float, m.get_center()[:2]))
    if not out:
        raise ValueError(f"{layer!r} holds no dots")
    if art is not None and (holder := next((h for h in art.get_family() if any(m is layer for m in h._submobjects)), None)) is not None:
        holder.remove(layer)
    return out


_OUTLINE = ("verbs", "terms", "pieces")


class _Due(LinearPath):
    """The node of an outline that bends and is not worked out yet: whoever reads it first has that done (`Posed._outlined`)."""

    def __getattr__(self, name: str):
        if name not in _OUTLINE:
            raise AttributeError(f"{type(self).__name__!r} object has no attribute {name!r}")
        return self._worked()[name]

    @property
    def widths(self):
        return self._worked().get("widths")

    @widths.setter
    def widths(self, value) -> None:
        self.__dict__["widths"] = value

    def _worked(self) -> dict:
        by = self.bent.by()
        by._settle()
        by._outlined()
        return self.__dict__


def due(path: VMobject, by: Bent) -> None:
    """Has the path bent by `by` from here on, and its outline worked out when something first reads it."""
    _light_stays(path.node)
    bent_by(path, by)
    for node in both(path.node):
        if node.__dict__.get("bent") is not None:  # what stands for it may have become another thing since
            for name in ("points", *_OUTLINE):
                node.__dict__.pop(name, None)
            node.__class__ = _Due


def bend(path: VMobject, by: Bent, shape: Bendable, columns: np.ndarray, values: Sequence[tuple], put: Callable = setattr) -> None:
    """Makes the path's outline `shape.points` plus the `columns` times the `values`, one (x, y) each, all told in the
    coordinates of what bends it."""
    node, Mi, by.shape = path.node, np.linalg.inv(by.M), shape
    if not np.array_equal(Mi, np.identity(2)):
        values = [(Mi[0, 0] * x + Mi[0, 1] * y, Mi[1, 0] * x + Mi[1, 1] * y) for x, y in values]
    if type(node) is Path:
        _light_stays(node)
        if node.widths is not None:
            node.widths = widths_cut(node.verbs, np.asarray(node.points, float).reshape(-1, 2), node.widths, shape)
        for name in ("verbs", "points"):
            node.__dict__.pop(name, None)
        node.__class__ = LinearPath
    terms = [(outline_columns((shape.points - by.t) @ Mi.T), AT_REST)]
    terms += moving(columns, values)
    made = LinearPath(shape.verbs, terms, pieces=shape.pieces)
    for name in _OUTLINE:
        put(node, name, getattr(made, name))
    for n in both(node):
        if type(n) is _Due:
            n.__class__ = LinearPath
    for m, _ in node.terms:
        m.flags.writeable = False  # copies share them
    bent_by(path, by)
    ANY[0] = True


def _light_stays(node) -> None:
    """Has the light on a path that is to bend go by its outline as it is now: that is cut, to bend, and edited no more."""
    if type(node) is Path and (lit := node.__dict__.get("lit")) is not None:
        node.lit = lit.kept(node)


def unbent(path: VMobject) -> None:
    """Has a path that was bent be a plain one again; its outline is the caller's to give."""
    node = path.node
    for name in _OUTLINE:
        node.__dict__.pop(name, None)
    node.__class__ = Path
    bent_by(path, None)


def bent_by(path: VMobject, by: Bent) -> None:
    path._bent = path.node.bent = by


__all__ = ["Limb"]
