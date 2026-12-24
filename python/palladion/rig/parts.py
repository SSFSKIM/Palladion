"""The parts of a figure on the SDK: what a joint carries whole, a plain limb, and outlines that bend.

A drawing that bends keeps its node, its paint and its place in the picture's tree: its outline is made a core `LinearPath` in
place (`bent`), a constant matrix times the values of whatever bends it."""

from __future__ import annotations

import math
import weakref
from typing import Callable, Sequence

import numpy as np

from palladion.core import Group as GroupNode
from palladion.core import LinearPath, Path
from palladion.core.linear import AT_REST, outline_columns
from palladion.ir import schema_fb as fb
from palladion.mobject.handle import Mobject
from palladion.mobject.layer import Layer
from palladion.mobject.membership import _PROBE, _affine, owner_of
from palladion.mobject.owner import Owner
from palladion.mobject.picture import ImageMobject
from palladion.mobject.vmobject import VMobject

from .bend import Bendable, widths_cut
from .chain import Chain, outline
from .reads import NONE3, both
from .sheet import ANY
from .skeleton import SIDES


class Carried(Owner):
    """What lies on a point of a figure and goes with it, whole. What joins it stays where it is seen. `M`, `t`: the map to the
    figure's coordinates from those of what holds it, where it lies inside a picture of its own size and place."""

    KEEPS_MEMBERS_PLACED = PLACES_ITSELF = True
    _members_moving, _between = Layer._members_moving, Layer._between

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

    def _at(self, x, y) -> tuple:
        (a, b), (c, d) = self._Mi.tolist()
        x, y = (v - o if o else v for v, o in zip((x, y), self._t.tolist()))
        return ((x if a == 1 else a * x) + b * y if b else x if a == 1 else a * x, c * x + d * y if c else y if d == 1 else d * y)

    def _member_groups(self, member, groups: list) -> list:
        x, y, a = self._joint._stands()
        c, s = math.cos(a), self._turns * math.sin(a)
        M, t = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1.0]]), np.array([*self._at(x, y), 0.0])
        out = []
        for pts, off in groups:
            if any(o is not None for o in off):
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

    def _along(self, chain: Chain) -> None:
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
        self._set_points(np.c_[np.array(cubic), np.zeros(len(cubic))])


def _curves(verbs, points):
    i, takes = 0, {fb.PathVerb.MoveTo: 1, fb.PathVerb.LineTo: 1, fb.PathVerb.QuadTo: 2, fb.PathVerb.CubicTo: 3}
    for v in verbs:
        if v != fb.PathVerb.Close:
            yield v, np.asarray(points[i:i + takes[v]], float)
            i += takes[v]


class Bent:
    """What bends an outline: `by`, a figure or a set of drawings, which says where the outline's points are at a line of the
    script (`_posed`), by the name `how` it keeps the outline's way of bending under; and the map from the outline's own
    coordinates to those of `by`."""

    def __init__(self, by, how, M: np.ndarray, t: np.ndarray):
        self.by, self.how, self.M, self.t = weakref.ref(by), how, M, t

    def to(self, by) -> "Bent":
        return Bent(by, self.how, self.M, self.t)

    def posed(self, path: VMobject) -> np.ndarray:
        """The path's points at this line, in the path's own coordinates."""
        out = np.array(path._pts, dtype=float)
        p = self.by()._posed(self.how, out[:, :2] @ self.M.T + self.t, path)
        out[:, :2] = (p - self.t) @ np.linalg.inv(self.M).T
        return out


def outlines(part: Mobject) -> list[VMobject]:
    """The paths of a part, back to front, each a plain outline or something refused in `bend`."""
    return [h for h in part.get_family() if h.node is not None and h._has_own_points() and not h._owns_members()]


def outline_of(path: VMobject) -> tuple[np.ndarray, np.ndarray]:
    """A path's verbs and points, in its own coordinates."""
    if type(path.node) is not Path or not isinstance(path, VMobject):
        raise TypeError(f"{path!r} can't bend: its outline is no plain path. Put it on a joint, which carries it whole")
    if isinstance(path, ImageMobject):
        path._hug()
    path._fold()
    return np.asarray(path.node.verbs), np.asarray(path.node.points, float).reshape(-1, 2)


def map_of(part: Mobject, top, own: bool = True) -> tuple[np.ndarray, np.ndarray]:
    """From a part's own coordinates to those of the owner `top` it is in; not `own`: from those of what holds it."""
    from palladion.mobject.frame import Frame

    groups, h = [(_PROBE.copy(), NONE3)], part
    if own:
        groups = Frame(part.node).map_groups(groups)
    while (o := owner_of(h)) is not None and o is not top:
        groups, h = o._member_groups(h, groups), o
    (a, off), = groups
    A, b = _affine(a, off)
    return np.asarray(A, float)[:2, :2], np.array([float(v) for v in b[:2]])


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


class Due(LinearPath):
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
    bent_by(path, by)
    for node in both(path.node):
        if node.__dict__.get("bent") is not None:  # what stands for it may have become another thing since
            for name in ("points", *_OUTLINE):
                node.__dict__.pop(name, None)
            node.__class__ = Due


def bend(path: VMobject, by: Bent, shape: Bendable, columns: np.ndarray, values: Sequence[tuple], put: Callable = setattr) -> None:
    """Makes the path's outline `shape.points` plus the `columns` times the `values`, one (x, y) each, all told in the
    coordinates of what bends it."""
    node, Mi = path.node, np.linalg.inv(by.M)
    if not np.array_equal(Mi, np.identity(2)):
        values = [(Mi[0, 0] * x + Mi[0, 1] * y, Mi[1, 0] * x + Mi[1, 1] * y) for x, y in values]
    if type(node) is Path:
        if node.widths is not None:
            node.widths = widths_cut(node.verbs, np.asarray(node.points, float).reshape(-1, 2), node.widths, shape.pieces)
        for name in ("verbs", "points"):
            node.__dict__.pop(name, None)
        node.__class__ = LinearPath
    terms = [(outline_columns((shape.points - by.t) @ Mi.T), AT_REST)]
    if len(values):
        terms.append((np.asarray(columns, dtype=np.float32), list(values)))
    made = LinearPath(shape.verbs, terms, pieces=shape.pieces)
    for name in _OUTLINE:
        put(node, name, getattr(made, name))
    for n in both(node):
        if type(n) is Due:
            n.__class__ = LinearPath
    for m, _ in node.terms:
        m.flags.writeable = False  # copies share them
    bent_by(path, by)
    ANY[0] = True


def bent_by(path: VMobject, by: Bent) -> None:
    path._bent = path.node.bent = by


__all__ = ["Limb"]
