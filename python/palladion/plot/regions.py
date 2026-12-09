"""Regions that follow a value: an area or a Riemann rectangle whose bounds or graph read
a tracker (C3 V7, the M2 follow-up). Each is a closed core `ExprPath`, a polygon whose
vertices are expressions, which the engine evaluates at every frame on which a value it
reads moves (V1's expression paths).

**Placement reads the box at the base values, once, as Manim does.** `next_to`,
`get_center`, `width` and the reads built on them take the box of the region's finite
vertices with every value they read at its base value (the value authored for it, the
scene's start for time), its transform's and its owners' included, evaluated in Python:
Manim places beside an area where the area is when placed. To follow the region as it
moves, read `region.live` (or place with `.always`), which reads the engine's box of the
drawn points (`node.read_box`) at every frame. `get_start` and `get_end` are the
polygon's first vertex (where Manim's closed polygon starts and ends) as an expression of
what it reads, so a point placed there follows. A read of the points themselves
(`points`, `get_all_points`, `point_from_proportion`, ..., on the region or on a group
that holds it) is refused: they are the engine's at each frame, not numbers in Python.

Two limits until V3's box hook is under this package: a region inside a rigid owner
(`InWorld(VGroup(region))`) is refused by the owner's read of its points, and a group's
read of its owners' transforms is V3's (`_base_box` gives the region's box through its
own transform only).

**Not clipped.** A constant region is clipped to the engine's box at build
(`graphing.clip_to_box`); a moving region reaches the renderer whole, as a filled plot
does. A vertex that is not finite (a pole inside the interval) is left out by the
engine's rule for expression paths: the segments that touch it are dropped and the
closed outline that lost it is drawn open, its fill closing across the pole's two
neighbours, where Manim's polygon runs out along the pole and back. A finite vertex far
outside the view stays where it is.
"""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core import ExprPath
from palladion.core.nodes import FromCurrent, Prop
from palladion.expr import Expr
from palladion.ir.schema_fb import ExprOp as Op
from palladion.ir.schema_fb import PathVerb
from palladion.mobject import Mobject, VMobject
from palladion.mobject.frame import frame_of
from palladion.mobject.handle import _authored_method
from palladion.mobject.membership import member_read, to_scene
from palladion.mobject.placement import _row, _stack
from palladion.theme.colors import Color
from palladion.theme.default import current_theme

_NONE3 = (None, None, None)
# The reads of points themselves, refused on a region and on a group that holds one.
_POINT_READS = frozenset({"get_all_points", "get_points_defining_boundary", "get_center_of_mass",
                          "get_boundary_point", "point_from_proportion", "get_anchors", "get_subpaths"})


def _prop_named(node, pid: int) -> Prop:
    for cls in type(node).__mro__:
        for p in vars(cls).values():
            if isinstance(p, Prop) and p.pid == pid:
                return p
    raise KeyError(pid)


class _AtBase(X._Eval):
    """An expression's value with every read at its base value (the value authored for
    the property it reads, itself evaluated so) and time at the scene's start."""

    def __init__(self, who: str) -> None:
        super().__init__()
        self.who = who
        self.reading: set = set()
        self.held: list = []

    def value(self, e: Expr, frame) -> np.float64:
        if e.op == Op.Read:
            v = self.memo.get(id(e))
            if v is None:
                v = self.memo[id(e)] = self._read(e.owner, frame)
            return v
        if e.op == Op.Time:
            return np.float64(0.0)
        if e.op == Op.RuntimeInput:
            raise NotImplementedError(f"{self.who}: its box at the base values reads a run-time input, whose default "
                                      "Python does not hold: read its box as the engine has it, from `.live`")
        return super().value(e, frame)

    def _read(self, target, frame) -> np.float64:
        if target.channel != "property" or target.captured:
            raise NotImplementedError(f"{self.who}: its box at the base values reads the geometry of another node "
                                      f"({target!r}), which Python does not evaluate: read its box as the engine has "
                                      "it, from `.live`")
        if target in self.reading:
            raise ValueError(f"{self.who}: the base value of {target!r} reads itself")
        p = _prop_named(target.node, target.property)
        v = target.node.base(p.name)
        if isinstance(v, FromCurrent):
            raise ValueError(f"{self.who}: {target!r} has no base value (FROM_CURRENT)")
        c = v if p.components == 1 else v[target.component]
        if not isinstance(c, Expr):  # a number is its value: no expression made for it (the memo keys on ids)
            return np.float64(c)
        self.held.append(c)  # held while the memo keys on its id
        self.reading.add(target)
        try:
            return self.value(c, frame)
        finally:
            self.reading.discard(target)


def at_base(values, who: str) -> np.ndarray:
    """`values` (numbers and expressions, any shape) with every read at its base value."""
    ev = _AtBase(who)
    a = np.asarray(values, dtype=object)
    with np.errstate(all="ignore"):
        out = [float(ev.value(v, None)) if isinstance(v, Expr) else float(v) for v in a.reshape(-1)]
    return np.array(out, dtype=float).reshape(a.shape)


class MovingRegion(Mobject):
    """A closed polygon whose vertices are expressions (a core `ExprPath`: a move to the
    first, a line to each next, a close), styled as a `VMobject`; what `get_area` and
    `get_riemann_rectangles` give where a bound or a graph reads a value that varies
    (module docstring)."""

    _VECTOR = True
    _BOUNDARY_ANCHORS = True

    def __init__(self, vertices, *, type_name: str = "Polygon", key: str | None = None,
                 expression_points: bool | None = None, **style) -> None:
        from .functions import ParametricFunction

        # expression_points= (a VMobject's): a region's points are expressions whatever it says
        theme = current_theme()
        rows = [tuple(np.asarray(p, dtype=object).reshape(-1)[:2]) for p in vertices]
        verbs = [PathVerb.MoveTo] + [PathVerb.LineTo] * (len(rows) - 1) + [PathVerb.Close]
        super().__init__(ExprPath(verbs, rows, join=theme.line_join, cap=theme.line_cap,
                                  miter_limit=theme.miter_limit, key=key, type_name=type_name))
        self._vertices = np.empty((len(rows), 3), dtype=object)
        for i, r in enumerate(rows):
            self._vertices[i] = [*r, 0.0]
        ParametricFunction._init_style(self, **style)

    # -- the base state ------------------------------------------------------------------
    def _base_vertices(self) -> np.ndarray:
        """Every vertex in the node's coordinates, every value read at its base value (a
        pole's vertex is not finite)."""
        return at_base(self._vertices, type(self).__name__)

    def _base_placed(self, owners: bool) -> np.ndarray:
        """The finite vertices at the base values, through the node's transform and, with
        `owners`, its owners' up to the scene: every value read there, a transform's
        included, at its base value, so a plain placement places once."""
        pts = self._base_vertices()
        pts = pts[np.all(np.isfinite(pts), axis=1)]  # a pole's vertex is not drawn: not placed either
        if len(pts) == 0:
            return np.zeros((0, 3))
        groups = frame_of(self).map_groups([(pts, _NONE3)])
        if owners:
            member_read(self)
            groups = to_scene(self, groups)
        return at_base(_stack(groups), type(self).__name__)

    def _base_box(self, which: str = "points"):
        """The box (lo, hi) of the finite vertices at the base values where its points are
        (through its node's transform, at the base values), which placement composes
        through the owners (V3's hook); a polygon's anchors are its points, so `which`
        names the same box."""
        pts = self._base_placed(owners=False)
        if len(pts) == 0:
            return [0.0] * 3, [0.0] * 3
        return list(pts.min(axis=0)), list(pts.max(axis=0))

    # -- placement: the box at the base values -------------------------------------------
    def _scene_groups(self, anchors: bool) -> list:
        """What placement reduces, its own and a group's that holds it (`get_center`,
        `next_to`, `width`, ...): the corners of the box of the finite vertices at the base
        values, in the scene (`_base_placed`). A read of points themselves, through a
        group too, is refused (`_POINT_READS`)."""
        if _authored_method() in _POINT_READS:
            self._point_groups(anchors)
        pts = self._base_placed(owners=True)
        if len(pts) == 0:
            return []
        lo, hi = pts.min(axis=0), pts.max(axis=0)
        return [(np.array([[(lo, hi)[i >> k & 1][k] for k in range(3)] for i in range(8)]), _NONE3)]

    def get_start(self):
        """Manim's first point of the polygon, its first vertex: an expression of what the
        region reads, through the node and its owners (a closed polygon ends where it
        starts, so `get_end` is the same point)."""
        member_read(self)
        return _row(to_scene(self, frame_of(self).map_groups([(self._vertices[:1], _NONE3)])), 0)

    def get_end(self):
        return self.get_start()

    def _has_own_points(self) -> bool:
        return True

    def get_num_points(self) -> int:
        """The control points a VMobject polygon through these corners holds: four per edge,
        the closing edge counted."""
        return 4 * len(self._vertices)

    def _point_groups(self, anchors: bool) -> list:
        raise TypeError(f"{type(self).__name__}: {_authored_method()} reads its points, which follow a value that "
                        "varies: they are the engine's at each frame, not numbers in Python. Placement reads its box "
                        "at the base values (get_center, get_critical_point, width, next_to), and get_start and "
                        "get_end its first vertex as an expression; to follow its box, read it from `.live` "
                        "(node.read_box, the engine's box of the drawn points)")

    def get_all_points(self):
        return self._point_groups(False)

    def get_points_defining_boundary(self):
        return self._point_groups(True)

    def get_center_of_mass(self):
        return self._point_groups(False)

    def get_boundary_point(self, direction):
        return self._point_groups(True)

    def point_from_proportion(self, alpha: float):
        return self._point_groups(False)

    @property
    def points(self):
        return self._point_groups(False)

    @points.setter
    def points(self, value) -> None:
        Mobject._assign_points(self, value)

    # -- a reveal --------------------------------------------------------------------------
    def _reveal(self, start, end) -> list:
        """A path's: the node's trim by proportion (`VMobject._reveal`), the closing edge
        counted as Manim's polygon counts it."""
        return VMobject._reveal(self, start, end)

    # -- paint ---------------------------------------------------------------------------
    def _get_paint(self, name: str):
        """A colour that is an expression (a Riemann rectangle's colour by the sign of its
        height) reads as its value at the base values."""
        if name.endswith("color"):
            v = self.node.base(name)
            if any(isinstance(c, Expr) for c in v):
                return Color(tuple(at_base(list(v), type(self).__name__)))
        return super()._get_paint(name)


__all__: list[str] = []
