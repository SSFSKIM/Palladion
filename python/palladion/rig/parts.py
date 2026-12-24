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
from palladion.mobject.membership import _PROBE, _affine, owner_of
from palladion.mobject.owner import Owner
from palladion.mobject.vmobject import VMobject

from .bend import Bendable
from .chain import Chain, outline
from .reads import NONE3


class Carried(Owner):
    """What lies on a joint and goes with it, whole."""

    def __init__(self, joint, rest: Sequence[float], *mobjects: Mobject):
        node = GroupNode(type_name="OnJoint")
        self._joint, self._rest = joint, (float(rest[0]), float(rest[1]), 0.0)
        super().__init__(node)
        for m in mobjects:
            m.shift(-np.array(self._rest))
        self.add(*mobjects)
        node.translation = (*(joint.node.read("translation", i) for i in (0, 1)), 0.0)
        node.angle = joint.node.read("angle")

    def _member_groups(self, member, groups: list) -> list:
        x, y, a = self._joint._stands()
        c, s = math.cos(a), math.sin(a)
        M, t = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1.0]]), np.array([x, y, 0.0])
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
    path._fold()
    return np.asarray(path.node.verbs), np.asarray(path.node.points, float).reshape(-1, 2)


def map_of(part: Mobject, top) -> tuple[np.ndarray, np.ndarray]:
    """From a part's own coordinates to those of the owner `top` it is in."""
    from palladion.mobject.frame import Frame

    groups, h = Frame(part.node).map_groups([(_PROBE.copy(), NONE3)]), part
    while (o := owner_of(h)) is not None and o is not top:
        groups, h = o._member_groups(h, groups), o
    (a, off), = groups
    A, b = _affine(a, off)
    return np.asarray(A, float)[:2, :2], np.array([float(v) for v in b[:2]])


def bend(path: VMobject, by: Bent, shape: Bendable, columns: np.ndarray, values: Sequence[tuple], put: Callable = setattr) -> None:
    """Makes the path's outline `shape.points` plus the `columns` times the `values`, one (x, y) each, all told in the
    coordinates of what bends it."""
    node, Mi = path.node, np.linalg.inv(by.M)
    if not np.array_equal(Mi, np.identity(2)):
        values = [(Mi[0, 0] * x + Mi[0, 1] * y, Mi[1, 0] * x + Mi[1, 1] * y) for x, y in values]
    if type(node) is Path:
        for name in ("verbs", "points"):
            node.__dict__.pop(name, None)
        node.__class__ = LinearPath
    put(node, "verbs", shape.verbs)
    terms = [(outline_columns((shape.points - by.t) @ Mi.T), AT_REST)]
    if len(values):
        terms.append((np.asarray(columns, dtype=np.float32), list(values)))
    put(node, "terms", tuple(LinearPath._term(k, len(shape.points), *term) for k, term in enumerate(terms)))
    put(node, "pieces", node._cuts(shape.pieces))
    path._bent = by


__all__ = ["Limb"]
